#!/usr/bin/env python3
"""review-changes.py - READ-ONLY audit of recent commits + uncommitted work.

Run from anywhere:   python3 review-changes.py --repo ~/nokia72-xnu/ios-topaz --last 15 --ci
Nothing is modified; revert commands are only printed.

Checks
  * .patch files   : exact hunk line counts (the "git apply silently truncates" trap)
  * new C files in patches : heuristic -Wdeclaration-after-statement
  * sweet-shell.c  : real clang -Wall -Wextra build flags, any __DATA/__DATA_CONST
                     emitted (sign_macho.py needs __DATA vmsize == 0), big stack buffers
  * *.sh / *.py    : syntax check
  * every commit   : red flags (fake/hack/bypass/...), removed error handling,
                     printf spam, size, CI result (needs `gh`, use --ci)
Verdict per commit: OK / REVIEW / SUSPECT (score based, see reasons).
"""
import argparse, os, re, shutil, subprocess, sys, tempfile, json

def run(cmd, cwd=None):
    p = subprocess.run(cmd, cwd=cwd, capture_output=True, text=True, errors="replace")
    return p.returncode, p.stdout, p.stderr

class Repo:
    def __init__(self, path):
        self.path = os.path.abspath(os.path.expanduser(path))
    def git(self, *a):
        rc, o, _ = run(["git", "-C", self.path, *a])
        return o if rc == 0 else ""
    def show_file(self, rev, path):
        rc, o, _ = run(["git", "-C", self.path, "show", f"{rev}:{path}"])
        return o if rc == 0 else None

# ---------------------------------------------------------------- patch checks
HUNK = re.compile(r"^@@ -(\d+)(?:,(\d+))? \+(\d+)(?:,(\d+))? @@")

def _is_header(lines, i):
    l = lines[i]
    if l.startswith("@@ ") or l.startswith("diff --git"):
        return True
    return l.startswith("--- ") and i + 1 < len(lines) and lines[i + 1].startswith("+++ ")

def check_hunks(text):
    """Return [(level, msg)] comparing declared hunk counts with the real body.
    FAIL = changed lines would be dropped/corrupt (git apply stops at the declared count),
    WARN = only extra trailing context lines (harmless, but fix it)."""
    lines = text.split("\n")
    if lines and lines[-1] == "":
        lines.pop()
    issues, i = [], 0
    while i < len(lines):
        m = HUNK.match(lines[i])
        if not m:
            i += 1
            continue
        at = i + 1
        old = int(m.group(2)) if m.group(2) is not None else 1
        new = int(m.group(4)) if m.group(4) is not None else 1
        body = []
        i += 1
        while i < len(lines):
            l = lines[i]
            if _is_header(lines, i):
                break
            if l in ("-- ", "--") and len(lines) - i <= 2:      # format-patch signature
                break
            if l.startswith("\\"):
                i += 1
                continue
            if l == "" or l[0] in " +-":
                body.append(l)
                i += 1
            else:
                break
        while body and body[-1] == "":      # trailing blank lines are separators, not context
            body.pop()
        ro = sum(1 for l in body if l == "" or l[0] in " -")
        rn = sum(1 for l in body if l == "" or l[0] in " +")
        if (ro, rn) == (old, new):
            continue
        fix = f"-> use @@ -{m.group(1)},{ro} +{m.group(3)},{rn} @@"
        a = b = k = 0                       # where git apply stops reading this hunk
        while k < len(body) and (a < old or b < new):
            l = body[k]
            if l == "" or l[0] == " ":
                a += 1; b += 1
            elif l[0] == "-":
                a += 1
            else:
                b += 1
            k += 1
        rest = body[k:]
        changed = sum(1 for l in rest if l and l[0] in "+-")
        if (a, b) != (old, new):
            issues.append(("FAIL", f"patch line {at}: header says -{old} +{new} but body has -{ro} +{rn} "
                                   f"(git apply rejects or truncates) {fix}"))
        elif changed:
            issues.append(("FAIL", f"patch line {at}: {changed} changed line(s) past the declared count are "
                                   f"silently dropped by git apply {fix}"))
        else:
            issues.append(("WARN", f"patch line {at}: {len(rest)} trailing context line(s) past the declared "
                                   f"count (harmless, sloppy) {fix}"))
    return issues

def new_files_in_patch(text):
    """{path: content} for files created by the patch (--- /dev/null)."""
    out, lines, i, cur = {}, text.split("\n"), 0, None
    while i < len(lines):
        l = lines[i]
        if l.startswith("--- /dev/null") and i + 1 < len(lines) and lines[i + 1].startswith("+++ b/"):
            cur = lines[i + 1][6:].split("\t")[0]
            out[cur] = []
            i += 2
            continue
        if cur and HUNK.match(l):
            i += 1
            continue
        if cur is not None:
            if l.startswith("+"):
                out[cur].append(l[1:])
            elif l.startswith("diff ") or l.startswith("--- "):
                cur = None
        i += 1
    return {k: "\n".join(v) for k, v in out.items()}

# ------------------------------------------------- decl-after-statement (heuristic)
DECL = re.compile(
    r"^\s*(?:static\s+|const\s+|volatile\s+|register\s+)*"
    r"(?:struct\s+\w+|union\s+\w+|enum\s+\w+|unsigned(?:\s+\w+)?|signed(?:\s+\w+)?|"
    r"u?int(?:8|16|32|64)_t|size_t|ssize_t|bool|char|short|int|long|float|double|\w+_t)"
    r"\b[\s\*]+\w+\s*(?:\[[^\]]*\])?\s*(?:=|;|,)")
STMT_START = re.compile(r"^\s*(if|for|while|switch|return|goto|break|continue|do|else|case|default)\b")

def decl_after_stmt(src):
    """Rough: flags a declaration that follows a statement in the same block."""
    hits, stack, pdepth = [], [], 0   # stack of [seen_stmt, is_initializer]
    for no, raw in enumerate(src.split("\n"), 1):
        line = re.sub(r'"(\\.|[^"\\])*"', '""', raw)
        line = re.sub(r"//.*", "", line)
        line = re.sub(r"/\*.*?\*/", "", line).strip()
        if not line or line.startswith("#") or line.startswith("*") or line.startswith("/*"):
            continue
        cont = pdepth > 0                 # continuation line of a multi-line expression
        pdepth = max(0, pdepth + line.count("(") - line.count(")"))
        is_decl = bool(DECL.match(line)) and not cont
        blk = stack[-1] if stack else None
        if blk is not None and is_decl and blk[0] and "(" not in line.split("=")[0]:
            hits.append((no, raw.strip()))
        for ch in line:
            if ch == "{":
                stack.append([False, "=" in line])
            elif ch == "}" and stack:
                _, init = stack.pop()
                if stack and not init:
                    stack[-1][0] = True
        if (blk is not None and not is_decl and not cont and any(b is blk for b in stack)
                and (line.endswith(";") or STMT_START.match(line))
                and not (line.startswith("}") and "=" in line)):
            blk[0] = True
    return hits

# ------------------------------------------------------------------ file checks
STACK_BUF = re.compile(r"^\s+(?:unsigned\s+)?(?:char|uint8_t)\s+\w+\[(\d+)\]")

def check_shell_c(text, name):
    res = []
    clang = shutil.which("clang")
    if not clang:
        return ["clang not found: skipped compile / __DATA check"]
    with tempfile.TemporaryDirectory() as td:
        src = os.path.join(td, os.path.basename(name))
        open(src, "w").write(text)
        rc, asm, err = run([clang, "-target", "arm64-apple-ios16.0", "-O2", "-ffreestanding", "-nostdlib",
                            "-fno-builtin", "-fno-stack-protector", "-Wall", "-Wextra", "-S", "-o", "-", src])
    nwarn = len(re.findall(r": warning:", err)); nerr = len(re.findall(r": error:", err))
    if rc != 0:
        res.append(f"FAIL clang: {nerr} error(s): " + (re.findall(r".*error:.*", err) or ["?"])[0])
    elif nwarn:
        res.append(f"WARN clang: {nwarn} warning(s), first: " + re.findall(r".*warning:.*", err)[0].split("/")[-1])
    data = [l.strip() for l in asm.split("\n") if "__DATA" in l]
    if data:
        res.append("FAIL __DATA/__DATA_CONST emitted (sign_macho.py asserts vmsize==0): " + "; ".join(data[:3]))
    for no, l in enumerate(text.split("\n"), 1):
        m = STACK_BUF.match(l)
        if m and int(m.group(1)) >= 4096:
            res.append(f"WARN line {no}: {m.group(1)}-byte stack buffer ({l.strip()})")
    return res or ["ok (compiles, no __DATA, no huge stack buffers)"]

def check_file(path, text):
    """Return list of 'LEVEL message' strings for one file at one revision."""
    out = []
    if text is None:
        return out
    if path.endswith(".patch"):
        for lvl, msg in check_hunks(text):
            out.append(f"{lvl} {msg}")
        for fn, body in new_files_in_patch(text).items():
            if fn.endswith((".c", ".cpp", ".h")):
                hits = decl_after_stmt(body)
                for no, l in hits[:3]:
                    out.append(f"INFO decl-after-statement (heuristic, advisory) {fn}:{no}: {l}")
                if len(hits) > 3:
                    out.append(f"INFO ... and {len(hits) - 3} more in {fn}")
    elif path.endswith("sweet-shell.c"):
        out += ["INFO " + m if m.startswith("ok") else m for m in check_shell_c(text, path)]
    elif path.endswith(".sh"):
        with tempfile.NamedTemporaryFile("w", suffix=".sh", delete=False) as f:
            f.write(text)
        rc, _, e = run(["bash", "-n", f.name]); os.unlink(f.name)
        if rc:
            out.append("FAIL bash -n: " + e.strip().split("\n")[-1])
    elif path.endswith(".py"):
        try:
            compile(text, path, "exec")
        except SyntaxError as e:
            out.append(f"FAIL python syntax: {e}")
    return out

# ---------------------------------------------------------------- diff analysis
def parse_diff(text):
    files, cur, in_hdr = {}, None, False
    for l in text.split("\n"):
        if l.startswith("diff --git"):
            cur, in_hdr = None, True
        elif in_hdr and l.startswith("+++ "):
            p = l[4:].split("\t")[0]
            cur = None if p == "/dev/null" else (p[2:] if p.startswith("b/") else p)
            if cur:
                files.setdefault(cur, {"add": [], "del": []})
        elif l.startswith("@@"):
            in_hdr = False
        elif not in_hdr and cur:
            if l.startswith("+"):
                files[cur]["add"].append(l[1:])
            elif l.startswith("-"):
                files[cur]["del"].append(l[1:])
    return files

def code_lines(path, lines, kind):
    """Strip the extra diff-in-diff prefix for .patch files so we look at real code."""
    if not path.endswith(".patch"):
        return lines
    # Inside a .patch file the code the patch ADDS carries an inner '+' whether the outer
    # diff added or removed that line, so both kinds look at inner '+' lines.
    return [l[1:] for l in lines if l.startswith("+")]

FLAGS = [
    (re.compile(r"\b(fake|faked|faking)\b", re.I), 2, "fakes behaviour"),
    (re.compile(r"\b(hack|hacky|kludge)\b", re.I), 1, "hack"),
    (re.compile(r"\b(workaround|bypass|bypassing)\b", re.I), 1, "workaround/bypass"),
    (re.compile(r"\b(for now|temporar(y|ily)|XXX|FIXME)\b", re.I), 1, "temporary/FIXME marker"),
]
GUARD = re.compile(r"\b(EROFS|EINVAL|EIO|ENOTSUP|EPERM|EACCES|panic|KASSERT|assert)\b|goto\s+\w*(err|fail|done)")

def score_commit(label, subject, files, repo, rev, ci):
    score, why, notes = 0, [], []
    added = removed = 0
    guard_removed, printfs = [], 0
    flag_hits = {}
    for p, d in files.items():
        a = code_lines(p, d["add"], "add"); r = code_lines(p, d["del"], "del")
        added += len(a); removed += len(r)
        if p.endswith((".md", ".txt")) or os.path.basename(p) == "review-changes.py":
            continue                      # prose / this script's own regexes: no red-flag scan
        for l in a:
            for rx, w, name in FLAGS:
                if rx.search(l):
                    flag_hits.setdefault(name, (w, l.strip()[:90]))
            if "printf(" in l:
                printfs += 1
        for l in r:
            if GUARD.search(l):
                guard_removed.append(l.strip()[:90])
        if p.endswith(".patch") and rev != "WORKTREE":      # history only: no score, current state is judged separately
            text = repo.show_file(rev, p)
            bad = [m for lvl, m in check_hunks(text or "") if lvl == "FAIL"]
            if bad:
                notes.append(f"{p}: had {len(bad)} broken hunk count(s) at this commit (see state section for HEAD)")
    for name, (w, ex) in flag_hits.items():
        score += w; why.append(f"red flag '{name}': {ex}")
    if guard_removed:
        score += 2; why.append(f"removes error handling/guards: {guard_removed[0]}"
                               + (f" (+{len(guard_removed) - 1} more)" if len(guard_removed) > 1 else ""))
    if printfs >= 15:
        score += 1; why.append(f"adds {printfs} printf lines (log spam?)")
    if added > 400:
        score += 1; why.append(f"large change (+{added}/-{removed}); hard to bisect")
    if ci == "failure":
        score += 1; why.append("CI failed for this commit and never went green on it")
    verdict = "SUSPECT" if score >= 4 else "REVIEW" if score >= 2 else "OK"
    return verdict, score, why, notes, added, removed

def _read(repo, p):
    try:
        return open(os.path.join(repo.path, p), errors="replace").read()
    except OSError:
        return None

def ci_map(repo, branch):
    if not shutil.which("gh"):
        return {}
    url = repo.git("remote", "get-url", "origin").strip()
    m = re.search(r"github\.com[:/](.+?)(?:\.git)?$", url)
    if not m:
        return {}
    rc, o, _ = run(["gh", "run", "list", "-R", m.group(1), "--branch", branch, "--limit", "100",
                    "--json", "headSha,conclusion"])
    res = {}
    if rc == 0:
        for r in json.loads(o or "[]"):
            sha, c = r["headSha"], r["conclusion"] or "running"
            if res.get(sha) != "success":
                res[sha] = c
    return res

# ------------------------------------------------------------------------- main
def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--repo", default=".")
    ap.add_argument("--last", type=int, default=15, help="number of recent commits to audit")
    ap.add_argument("--base", help="audit BASE..HEAD instead of --last")
    ap.add_argument("--ci", action="store_true", help="look up GitHub Actions result per commit (needs gh)")
    ap.add_argument("--no-worktree", action="store_true")
    a = ap.parse_args()
    repo = Repo(a.repo)
    if not repo.git("rev-parse", "--git-dir"):
        sys.exit(f"{repo.path} is not a git repo")
    branch = repo.git("rev-parse", "--abbrev-ref", "HEAD").strip()
    ci = ci_map(repo, branch) if a.ci else {}
    rng = [f"{a.base}..HEAD"] if a.base else [f"-{a.last}"]
    log = repo.git("log", "--no-merges", "--format=%H\t%h\t%ad\t%s", "--date=format:%m-%d %H:%M", *rng)
    results, churn = [], {}

    if not a.no_worktree:
        st = repo.git("status", "--porcelain=v1", "-uall").strip()
        if st:
            files = parse_diff(repo.git("diff", "HEAD", "--no-renames", "-U0"))
            for l in st.split("\n"):
                if l.startswith("??"):
                    p = l[3:]
                    t = _read(repo, p)
                    if t is not None:
                        files[p] = {"add": t.split("\n"), "del": []}
            results.append(("WORKTREE", "-------", "now", "UNCOMMITTED CHANGES", files))

    for row in filter(None, log.split("\n")):
        sha, short, when, subj = row.split("\t", 3)
        files = parse_diff(repo.git("show", "--format=", "--no-renames", "-U0", sha))
        for p in files:
            churn.setdefault(p, []).append(short)
        results.append((sha, short, when, subj, files))

    print(f"== ios-topaz change review  repo={repo.path}  branch={branch}  items={len(results)}")

    # ---- current state: judge every touched file ONCE, as it is now (worktree if dirty, else HEAD)
    touched = sorted({p for r in results for p in r[4]})
    dirty = bool(results and results[0][0] == "WORKTREE")
    print(f"\n== state of the tree ({'working tree' if dirty else 'HEAD'}), {len(touched)} touched file(s)")
    nfail = nwarn = 0
    for p in touched:
        text = _read(repo, p) if dirty else repo.show_file("HEAD", p)
        msgs = check_file(p, text)
        for m in msgs:
            lvl = m.split(" ", 1)[0]
            nfail += lvl == "FAIL"; nwarn += lvl == "WARN"
            if lvl != "INFO" or not m.startswith("INFO ok"):
                print(f"    {m.split(' ', 1)[0]:<4} {p}: {m.split(' ', 1)[1]}")
    print(f"   -> {nfail} FAIL, {nwarn} WARN  (FAIL = fix before pushing; INFO = advisory)")

    print("\n== per-commit risk (semantic flags + CI only; format problems are judged above)")
    summary = {"OK": 0, "REVIEW": 0, "SUSPECT": 0}
    suspects = []
    for sha, short, when, subj, files in results:
        v, s, why, notes, ad, rm = score_commit(short, subj, files, repo, sha, ci.get(sha))
        summary[v] += 1
        tag = f" CI={ci[sha]}" if sha in ci else ""
        print(f"\n[{v:<7}] {short} {when}  +{ad}/-{rm}{tag}  {subj[:80]}")
        for w in why:
            print(f"    ! {w}")
        for n in notes[:4]:
            print(f"    . {n}")
        if v == "SUSPECT" and sha != "WORKTREE":
            suspects.append((short, subj))

    hot = sorted(((len(v), k) for k, v in churn.items() if len(v) >= 4), reverse=True)
    if hot:
        print("\n== churn hotspots (files rewritten in >=4 audited commits; consider stabilising / splitting):")
        for n, k in hot:
            print(f"    {n:>3}x {k}")
    print(f"\n== summary: {summary['OK']} OK, {summary['REVIEW']} REVIEW, {summary['SUSPECT']} SUSPECT")
    if suspects:
        print("\n== revert candidates (NOT executed; newest first; read each diff before running):")
        for short, subj in suspects:
            print(f"    git revert --no-commit {short}   # {subj[:70]}")
        print("    After reverting any commit that touches xnu/patches/*.patch, re-run this script:")
        print("    reverts of patch-in-patch lines can conflict, and hunk counts must stay exact.")

if __name__ == "__main__":
    main()
