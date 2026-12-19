#include <stdint.h>
#include <stddef.h>

/* XNU arm64 BSD syscall numbers (bsd/kern/syscalls.master) */
#define SYS_read            3
#define SYS_write           4
#define SYS_open            5
#define SYS_close           6
#define SYS_getpid          20
#define SYS_accept          30
#define SYS_select          93
#define SYS_socket          97
#define SYS_bind            104
#define SYS_setsockopt      105
#define SYS_listen          106
#define SYS_lseek           199
#define SYS_sysctl          202
#define SYS_stat64          338
#define SYS_getdirentries64 344

#define O_RDONLY            0
#define O_RDWR              2

#define AF_INET             2
#define SOCK_STREAM         1
#define SOL_SOCKET          0xffff
#define SO_REUSEADDR        0x0004

#define CTL_KERN            1
#define KERN_OSTYPE         1
#define KERN_OSRELEASE      2
#define KERN_VERSION        4
#define KERN_HOSTNAME       10

#define CTL_HW              6
#define HW_MACHINE          1
#define HW_MODEL            2
#define HW_NCPU             3
#define HW_PAGESIZE         7
#define HW_MEMSIZE          24

struct xnu_timeval {
	int64_t tv_sec;
	int32_t tv_usec;
	int32_t pad;
};

/* BSD/XNU sockaddr_in includes sin_len as byte 0 */
struct xnu_sockaddr_in {
	uint8_t  sin_len;
	uint8_t  sin_family;
	uint16_t sin_port;
	uint32_t sin_addr;
	uint8_t  sin_zero[8];
};

struct xnu_dirent64 {
	uint64_t d_ino;
	uint64_t d_seekoff;
	uint16_t d_reclen;
	uint16_t d_namlen;
	uint8_t  d_type;
	char     d_name[1024];
};

static inline long syscall6(long num, long a0, long a1, long a2, long a3, long a4, long a5)
{
	register long x0 __asm__("x0") = a0;
	register long x1 __asm__("x1") = a1;
	register long x2 __asm__("x2") = a2;
	register long x3 __asm__("x3") = a3;
	register long x4 __asm__("x4") = a4;
	register long x5 __asm__("x5") = a5;
	register long x16 __asm__("x16") = num;
	long err = 0;

	__asm__ volatile(
		"svc #0x80\n\t"
		"cset %1, cs\n\t"
		: "+r"(x0), "=r"(err), "+r"(x1), "+r"(x2), "+r"(x3), "+r"(x4), "+r"(x5), "+r"(x16)
		:
		: "x6", "x7", "x8", "x9", "x10", "x11", "x12", "x13", "x14", "x15", "x17", "memory", "cc"
	);
	return err ? -x0 : x0;
}

static long sys_read(int fd, void *buf, size_t n) { return syscall6(SYS_read, fd, (long)buf, n, 0, 0, 0); }
static long sys_write(int fd, const void *buf, size_t n) { return syscall6(SYS_write, fd, (long)buf, n, 0, 0, 0); }
static int sys_open(const char *p, int flags, int mode) { return (int)syscall6(SYS_open, (long)p, flags, mode, 0, 0, 0); }
static int sys_close(int fd) { return (int)syscall6(SYS_close, fd, 0, 0, 0, 0, 0); }
static int sys_getpid(void) { return (int)syscall6(SYS_getpid, 0, 0, 0, 0, 0, 0); }
static int sys_socket(int dom, int type, int proto) { return (int)syscall6(SYS_socket, dom, type, proto, 0, 0, 0); }
static int sys_setsockopt(int s, int lvl, int opt, const void *v, uint32_t len) { return (int)syscall6(SYS_setsockopt, s, lvl, opt, (long)v, len, 0); }
static int sys_bind(int s, const void *addr, uint32_t len) { return (int)syscall6(SYS_bind, s, (long)addr, len, 0, 0, 0); }
static int sys_listen(int s, int backlog) { return (int)syscall6(SYS_listen, s, backlog, 0, 0, 0, 0); }
static int sys_accept(int s, void *addr, uint32_t *len) { return (int)syscall6(SYS_accept, s, (long)addr, (long)len, 0, 0, 0); }
static int sys_select(int nd, void *in, void *ou, void *ex, struct xnu_timeval *tv) { return (int)syscall6(SYS_select, nd, (long)in, (long)ou, (long)ex, (long)tv, 0); }
static int sys_sysctl(int *mib, uint32_t n, void *oldp, size_t *oldlen, void *newp, size_t newlen) { return (int)syscall6(SYS_sysctl, (long)mib, n, (long)oldp, (long)oldlen, (long)newp, newlen); }
static int sys_stat64(const char *p, void *st) { return (int)syscall6(SYS_stat64, (long)p, (long)st, 0, 0, 0, 0); }
static long sys_getdirentries64(int fd, void *buf, size_t sz, int64_t *pos) { return syscall6(SYS_getdirentries64, fd, (long)buf, sz, (long)pos, 0, 0); }

void *memset(void *dst, int c, size_t n)
{
	uint8_t *d = (uint8_t *)dst;
	while (n--) *d++ = (uint8_t)c;
	return dst;
}

void *memcpy(void *dst, const void *src, size_t n)
{
	uint8_t *d = (uint8_t *)dst;
	const uint8_t *s = (const uint8_t *)src;
	while (n--) *d++ = *s++;
	return dst;
}

static size_t slen(const char *s)
{
	size_t n = 0;
	while (s[n]) n++;
	return n;
}

static int scmp(const char *a, const char *b)
{
	while (*a && *a == *b) { a++; b++; }
	return (uint8_t)*a - (uint8_t)*b;
}

static int sncmp(const char *a, const char *b, size_t n)
{
	while (n && *a && *a == *b) { a++; b++; n--; }
	return n ? ((uint8_t)*a - (uint8_t)*b) : 0;
}

static void fd_puts(int fd, const char *s)
{
	sys_write(fd, s, slen(s));
}

static void fd_putu64(int fd, uint64_t v)
{
	char buf[24];
	int i = 0;
	if (v == 0) {
		sys_write(fd, "0", 1);
		return;
	}
	while (v > 0) {
		buf[i++] = (char)('0' + (v % 10));
		v /= 10;
	}
	while (i--) sys_write(fd, &buf[i], 1);
}

static void fd_puthex(int fd, uint64_t v, int width)
{
	const char hex[] = "0123456789abcdef";
	char buf[16];
	for (int i = width - 1; i >= 0; i--) {
		buf[i] = hex[v & 0xf];
		v >>= 4;
	}
	sys_write(fd, buf, (size_t)width);
}

static uint64_t parse_u64(const char *s)
{
	uint64_t v = 0;
	int base = 10;
	if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) {
		base = 16;
		s += 2;
	}
	while (*s) {
		char c = *s++;
		uint64_t d;
		if (c >= '0' && c <= '9') d = (uint64_t)(c - '0');
		else if (base == 16 && c >= 'a' && c <= 'f') d = (uint64_t)(c - 'a' + 10);
		else if (base == 16 && c >= 'A' && c <= 'F') d = (uint64_t)(c - 'A' + 10);
		else break;
		v = v * (uint64_t)base + d;
	}
	return v;
}

static void sysctl_str(int a, int b, char *out, size_t outsz)
{
	int mib[2] = { a, b };
	size_t len = outsz - 1;
	memset(out, 0, outsz);
	if (sys_sysctl(mib, 2, out, &len, NULL, 0) < 0) {
		memcpy(out, "unknown", 8);
	}
}

static uint64_t sysctl_u64(int a, int b)
{
	int mib[2] = { a, b };
	uint64_t v64 = 0;
	size_t len = sizeof(v64);
	if (sys_sysctl(mib, 2, &v64, &len, NULL, 0) < 0) return 0;
	if (len == 4) return (uint32_t)v64;
	return v64;
}

static void print_fastfetch(int fd)
{
	char ostype[32], osrel[32], mach[32], model[32], kver[160];
	sysctl_str(CTL_KERN, KERN_OSTYPE, ostype, sizeof(ostype));
	sysctl_str(CTL_KERN, KERN_OSRELEASE, osrel, sizeof(osrel));
	sysctl_str(CTL_HW, HW_MACHINE, mach, sizeof(mach));
	sysctl_str(CTL_HW, HW_MODEL, model, sizeof(model));
	sysctl_str(CTL_KERN, KERN_VERSION, kver, sizeof(kver));

	/* Trim kver at first ':' for clean one-line display */
	for (size_t i = 0; kver[i]; i++) {
		if (kver[i] == ':' || kver[i] == '\n') { kver[i] = '\0'; break; }
	}

	uint64_t ncpu = sysctl_u64(CTL_HW, HW_NCPU);
	uint64_t pagesz = sysctl_u64(CTL_HW, HW_PAGESIZE);
	uint64_t mem_mb = sysctl_u64(CTL_HW, HW_MEMSIZE) / (1024ULL * 1024ULL);

	fd_puts(fd, "\n");
	fd_puts(fd, "        .:'           root@nokia72-xnu\n");
	fd_puts(fd, "    __ :'__           ----------------\n");
	fd_puts(fd, " .'`  `-'  ``.        OS:      "); fd_puts(fd, ostype); fd_puts(fd, " "); fd_puts(fd, osrel); fd_puts(fd, " (arm64)\n");
	fd_puts(fd, ":          .-'        Host:    Nokia 7.2 (ddv / SDM660)\n");
	fd_puts(fd, ":         :           Kernel:  "); fd_puts(fd, kver); fd_puts(fd, "\n");
	fd_puts(fd, " :         `-;        Model:   "); fd_puts(fd, mach); fd_puts(fd, " / "); fd_puts(fd, model); fd_puts(fd, "\n");
	fd_puts(fd, "  `.__.-.__.'         CPU:     Kryo 260 Gold ("); fd_putu64(fd, ncpu); fd_puts(fd, " cores)\n");
	fd_puts(fd, "                      Memory:  "); fd_putu64(fd, mem_mb); fd_puts(fd, " MiB (page "); fd_putu64(fd, pagesz); fd_puts(fd, "B)\n");
	fd_puts(fd, "                      Display: 1080x2340 AppleCLCD fbcon\n");
	fd_puts(fd, "                      Network: ue0 192.168.7.2 (CDC-ECM)\n");
	fd_puts(fd, "                      Shell:   sweet-sh PID "); fd_putu64(fd, (uint64_t)sys_getpid()); fd_puts(fd, " (:2323)\n\n");
}

static void cmd_ls(int cfd, const char *path)
{
	int dfd = sys_open(path, O_RDONLY, 0);
	if (dfd < 0) {
		fd_puts(cfd, "ls: open failed (err="); fd_putu64(cfd, (uint64_t)(-dfd)); fd_puts(cfd, ")\n");
		return;
	}
	uint8_t buf[2048];
	int64_t pos = 0;
	for (;;) {
		long n = sys_getdirentries64(dfd, buf, sizeof(buf), &pos);
		if (n <= 0) break;
		size_t off = 0;
		while (off + 21 <= (size_t)n) {
			struct xnu_dirent64 *de = (struct xnu_dirent64 *)(buf + off);
			if (de->d_reclen == 0) break;
			fd_puts(cfd, "  ");
			fd_puts(cfd, de->d_name);
			if (de->d_type == 4) fd_puts(cfd, "/");
			fd_puts(cfd, "\n");
			off += de->d_reclen;
		}
	}
	sys_close(dfd);
}

static void cmd_cat(int cfd, const char *path)
{
	int fd = sys_open(path, O_RDONLY, 0);
	if (fd < 0) {
		fd_puts(cfd, "cat: open failed (err="); fd_putu64(cfd, (uint64_t)(-fd)); fd_puts(cfd, ")\n");
		return;
	}
	char buf[512];
	for (int iter = 0; iter < 32; iter++) {
		long n = sys_read(fd, buf, sizeof(buf));
		if (n <= 0) break;
		sys_write(cfd, buf, (size_t)n);
	}
	fd_puts(cfd, "\n");
	sys_close(fd);
}

static void cmd_stat(int cfd, const char *path)
{
	uint8_t st[256];
	memset(st, 0, sizeof(st));
	int rc = sys_stat64(path, st);
	if (rc < 0) {
		fd_puts(cfd, "stat: failed (err="); fd_putu64(cfd, (uint64_t)(-rc)); fd_puts(cfd, ")\n");
		return;
	}
	/* XNU arm64 struct stat64: st_dev@0(4), st_mode@4(2), st_nlink@6(2), st_ino@8(8), uid@16(4), gid@20(4), rdev@24(4), size@72(8) */
	uint16_t mode = *(uint16_t *)(st + 4);
	uint32_t rdev = *(uint32_t *)(st + 24);
	uint64_t size = *(uint64_t *)(st + 72);
	fd_puts(cfd, path);
	fd_puts(cfd, ": mode=0x"); fd_puthex(cfd, mode, 4);
	fd_puts(cfd, " rdev=0x"); fd_puthex(cfd, rdev, 8);
	fd_puts(cfd, " size="); fd_putu64(cfd, size);
	fd_puts(cfd, "\n");
}

static int sysctl_name2oid(const char *name, int *oid, uint32_t *oid_len)
{
	int q[2] = { 0, 3 }; /* CTL_UNSPEC, name2oid */
	size_t bytes = (*oid_len) * sizeof(int);
	int rc = sys_sysctl(q, 2, oid, &bytes, (void *)name, slen(name));
	if (rc < 0) return rc;
	*oid_len = (uint32_t)(bytes / sizeof(int));
	return 0;
}

static void cmd_sysctl(int cfd, const char *arg)
{
	while (*arg == ' ') arg++;
	if (!*arg) {
		fd_puts(cfd, "usage: sysctl <name|a.b>  (e.g. kern.bootargs, 1.4, 6.24)\n");
		return;
	}
	int mib[8];
	uint32_t n = 0;
	if (*arg >= '0' && *arg <= '9') {
		const char *p = arg;
		while (*p && n < 8) {
			mib[n++] = (int)parse_u64(p);
			while (*p && *p != '.') p++;
			if (*p == '.') p++;
		}
	} else {
		n = 8;
		if (sysctl_name2oid(arg, mib, &n) < 0) {
			fd_puts(cfd, "sysctl: unknown OID\n");
			return;
		}
	}
	uint8_t buf[512];
	size_t len = sizeof(buf) - 1;
	memset(buf, 0, sizeof(buf));
	int rc = sys_sysctl(mib, n, buf, &len, NULL, 0);
	if (rc < 0) {
		fd_puts(cfd, "sysctl failed (err="); fd_putu64(cfd, (uint64_t)(-rc)); fd_puts(cfd, ")\n");
		return;
	}
	if (len == 4) {
		fd_putu64(cfd, *(uint32_t *)buf); fd_puts(cfd, "\n");
	} else if (len == 8 && (buf[0] < 0x20 || buf[1] == 0)) {
		fd_putu64(cfd, *(uint64_t *)buf); fd_puts(cfd, "\n");
	} else {
		buf[len] = 0;
		fd_puts(cfd, (char *)buf); fd_puts(cfd, "\n");
	}
}

static void cmd_cpufreq(int cfd, const char *arg)
{
	int mode_oid[8], mhz_oid[8];
	uint32_t mode_n = 8, mhz_n = 8;
	if (sysctl_name2oid("hw.sweet_cpufreq_mode", mode_oid, &mode_n) < 0 ||
	    sysctl_name2oid("hw.sweet_cpufreq_mhz", mhz_oid, &mhz_n) < 0) {
		fd_puts(cfd, "cpufreq: sysctl OIDs not found\n");
		return;
	}
	int mode = 0, mhz = 0;
	size_t sz = sizeof(int);
	if (*arg >= '0' && *arg <= '2') {
		int next = *arg - '0';
		int rc = sys_sysctl(mode_oid, mode_n, &mode, &sz, &next, sizeof(next));
		if (rc < 0) {
			fd_puts(cfd, "cpufreq: write failed (err="); fd_putu64(cfd, (uint64_t)(-rc)); fd_puts(cfd, ")\n");
			return;
		}
		struct xnu_timeval tv = { 0, 70000, 0 };
		sys_select(0, NULL, NULL, NULL, &tv);
	}
	sz = sizeof(int);
	sys_sysctl(mode_oid, mode_n, &mode, &sz, NULL, 0);
	sz = sizeof(int);
	sys_sysctl(mhz_oid, mhz_n, &mhz, &sz, NULL, 0);
	fd_puts(cfd, "cpufreq: mode="); fd_putu64(cfd, (uint64_t)mode);
	fd_puts(cfd, " target_gold="); fd_putu64(cfd, (uint64_t)mhz);
	fd_puts(cfd, " MHz\n");
}

static uint64_t xnu_now_us(void)
{
	struct xnu_timeval tv = { 0, 0, 0 };
	syscall6(116, (long)&tv, 0, 0, 0, 0, 0); /* SYS_gettimeofday */
	return (uint64_t)tv.tv_sec * 1000000ULL + (uint64_t)tv.tv_usec;
}

static void cmd_bench(int cfd)
{
	uint64_t acc = 1;
	uint64_t t0 = xnu_now_us();
	for (uint64_t i = 1; i <= 100000000ULL; i++) {
		acc = acc * 6364136223846793005ULL + i;
		__asm__ volatile("" : "+r"(acc));
	}
	uint64_t t1 = xnu_now_us();
	uint64_t ms = (t1 >= t0) ? ((t1 - t0) / 1000ULL) : 0;
	fd_puts(cfd, "bench: 100M iters in "); fd_putu64(cfd, ms);
	fd_puts(cfd, " ms (chk=0x"); fd_puthex(cfd, acc, 8); fd_puts(cfd, ")\n");
}

static uint64_t parse_u(const char *s);

static void cmd_dmesg(int cfd, const char *arg)
{
	int oid_log[8], oid_pos[8], oid_tot[8];
	uint32_t n_log = 8, n_pos = 8, n_tot = 8;
	if (sysctl_name2oid("hw.sweet_log", oid_log, &n_log) < 0 ||
	    sysctl_name2oid("hw.sweet_log_pos", oid_pos, &n_pos) < 0) {
		fd_puts(cfd, "dmesg: hw.sweet_log not available\n");
		return;
	}
	const char *sp = arg;
	while (*sp == ' ') sp++;
	uint64_t pos = 0;
	int keep_pos = 0;
	if (sp[0] == 'n' && sp[1] == 'e' && sp[2] == 'w' && (sp[3] == 0 || sp[3] == ' ')) {
		keep_pos = 1;
	} else if (*sp >= '0' && *sp <= '9') {
		uint64_t tail = parse_u(sp);
		uint64_t total = 0;
		size_t tsz = sizeof(total);
		if (sysctl_name2oid("hw.sweet_log_total", oid_tot, &n_tot) == 0 &&
		    sys_sysctl(oid_tot, n_tot, &total, &tsz, NULL, 0) == 0 && total > tail) {
			pos = total - tail;
		}
	}
	if (!keep_pos) {
		sys_sysctl(oid_pos, n_pos, NULL, NULL, &pos, sizeof(pos));
	}
	char buf[2048];
	uint64_t sent = 0;
	for (;;) {
		size_t len = sizeof(buf);
		if (sys_sysctl(oid_log, n_log, buf, &len, NULL, 0) < 0 || len == 0) {
			break;
		}
		size_t start = 0;
		for (size_t i = 0; i < len; i++) {
			if (buf[i] == '\0') {
				if (i > start) sys_write(cfd, buf + start, i - start);
				start = i + 1;
			}
		}
		if (len > start) sys_write(cfd, buf + start, len - start);
		sent += len;
	}
	if (sent == 0) {
		fd_puts(cfd, "(no new kernel log bytes)\n");
	} else {
		fd_puts(cfd, "\n");
	}
}

static uint64_t parse_u(const char *s)
{
	uint64_t v = 0; int base = 10;
	if (s[0]=='0' && (s[1]=='x'||s[1]=='X')) { base=16; s+=2; }
	for (;; s++) {
		int d;
		if (*s>='0'&&*s<='9') d=*s-'0';
		else if (base==16&&*s>='a'&&*s<='f') d=*s-'a'+10;
		else if (base==16&&*s>='A'&&*s<='F') d=*s-'A'+10;
		else break;
		v = v*base + (uint64_t)d;
	}
	return v;
}

static void wr_oid(const char *name, int val)
{
	int oid[8]; uint32_t n=8; size_t sz=sizeof(int);
	if (sysctl_name2oid(name, oid, &n) < 0) return;
	sys_sysctl(oid, n, NULL, &sz, &val, sizeof(val));
}

static void cmd_reg(int cfd, const char *arg)
{
	int oid[8]; uint32_t n=8; size_t sz=sizeof(int); int val=0;
	const char *sp = arg;
	while (*sp==' ') sp++;
	if (!*sp) { fd_puts(cfd, "usage: reg <off> [val]\n"); return; }
	wr_oid("hw.sweet_emmc_reg_off", (int)parse_u(sp));
	while (*sp && *sp!=' ') sp++;
	while (*sp==' ') sp++;
	if (*sp) wr_oid("hw.sweet_emmc_reg_val", (int)parse_u(sp));
	if (sysctl_name2oid("hw.sweet_emmc_reg_val", oid, &n) == 0)
		sys_sysctl(oid, n, &val, &sz, NULL, 0);
	fd_puts(cfd, "reg: 0x"); fd_puthex(cfd, (uint32_t)val, 8); fd_puts(cfd, "\n");
}

static void cmd_emmc(int cfd, const char *arg)
{
	int oid[8]; uint32_t n=8; size_t sz=sizeof(int); int st=-1, parts=0;
	const char *sp = arg;
	while (*sp==' ') sp++;
	if (*sp) {
		wr_oid("hw.sweet_emmc_mode", (int)parse_u(sp));
		while (*sp && *sp!=' ') sp++;
		while (*sp==' ') sp++;
		if (*sp) {
			wr_oid("hw.sweet_emmc_bus_width", (int)parse_u(sp));
			while (*sp && *sp!=' ') sp++;
			while (*sp==' ') sp++;
			if (*sp) wr_oid("hw.sweet_emmc_vspec_clr", (int)parse_u(sp));
		}
	}
	wr_oid("hw.sweet_emmc_probe", 1);
	if (sysctl_name2oid("hw.sweet_emmc_status", oid, &n) == 0)
		sys_sysctl(oid, n, &st, &sz, NULL, 0);
	n=8; sz=sizeof(int);
	if (sysctl_name2oid("hw.sweet_emmc_parts", oid, &n) == 0)
		sys_sysctl(oid, n, &parts, &sz, NULL, 0);
	fd_puts(cfd, "emmc: status="); fd_putu64(cfd, (uint64_t)(int64_t)st);
	fd_puts(cfd, " parts="); fd_putu64(cfd, (uint64_t)(int64_t)parts);
	fd_puts(cfd, " (0=ok)\n");
}

static void cmd_gpt(int cfd, const char *arg)
{
	while (*arg == ' ') arg++;
	int do_probe = (scmp(arg, "probe") == 0);

	int fd = sys_open("/dev/rdisk0", O_RDONLY, 0);
	if (fd < 0) {
		fd_puts(cfd, "gpt: open /dev/rdisk0 failed (err=");
		fd_putu64(cfd, (uint64_t)(-fd));
		fd_puts(cfd, ")\n");
		return;
	}

	uint8_t sec[512];
	/* Skip LBA 0 (protective MBR), read LBA 1 (GPT header) */
	if (sys_read(fd, sec, 512) != 512 || sys_read(fd, sec, 512) != 512) {
		fd_puts(cfd, "gpt: short read on LBA 0..1\n");
		sys_close(fd);
		return;
	}
	if (sec[0]!='E'||sec[1]!='F'||sec[2]!='I'||sec[3]!=' '||
	    sec[4]!='P'||sec[5]!='A'||sec[6]!='R'||sec[7]!='T') {
		fd_puts(cfd, "gpt: invalid EFI PART signature\n");
		sys_close(fd);
		return;
	}

	uint64_t entry_lba = 0;
	uint32_t nent = 0, esz = 0;
	memcpy(&entry_lba, sec + 72, 8);
	memcpy(&nent, sec + 80, 4);
	memcpy(&esz, sec + 84, 4);

	if (esz != 128 || nent == 0 || nent > 128 || entry_lba < 2) {
		fd_puts(cfd, "gpt: unexpected header geometry\n");
		sys_close(fd);
		return;
	}

	/* Advance sequentially to entry_lba */
	for (uint64_t lba = 2; lba < entry_lba; lba++) {
		if (sys_read(fd, sec, 512) != 512) {
			sys_close(fd);
			return;
		}
	}

	uint32_t sectors = (nent * 128u + 511u) / 512u;
	uint32_t unit = 0;
	for (uint32_t sp = 0; sp < sectors; sp++) {
		if (sys_read(fd, sec, 512) != 512) break;
		for (uint32_t k = 0; k < 4u && (sp * 4u + k) < nent; k++) {
			const uint8_t *e = sec + k * 128u;
			uint64_t first = 0, last = 0;
			memcpy(&first, e + 32, 8);
			memcpy(&last, e + 40, 8);
			if (first == 0 && last == 0) continue;
			unit++;

			char name[40];
			unsigned c = 0;
			for (; c < 36u; c++) {
				uint16_t ch = (uint16_t)(e[56u + 2u * c] | (e[57u + 2u * c] << 8));
				if (ch == 0 || ch > 0x7fu) break;
				name[c] = (char)ch;
			}
			name[c] = '\0';

			uint64_t mib = ((last - first + 1ull) * 512ull) >> 20;
			fd_puts(cfd, "disk0s"); fd_putu64(cfd, unit);
			fd_puts(cfd, "\t"); fd_puts(cfd, name);
			fd_puts(cfd, "\t"); fd_putu64(cfd, mib); fd_puts(cfd, " MiB");

			if (do_probe && mib >= 1) {
				char pdev[32];
				const char *pfx = "/dev/rdisk0s";
				size_t pi = 0;
				while (pfx[pi]) { pdev[pi] = pfx[pi]; pi++; }
				if (unit >= 10) pdev[pi++] = (char)('0' + (unit / 10));
				pdev[pi++] = (char)('0' + (unit % 10));
				pdev[pi] = '\0';

				int pfd = sys_open(pdev, O_RDONLY, 0);
				if (pfd >= 0) {
					uint8_t sb[512];
					if (sys_read(pfd, sb, 512) == 512) {
						if (sb[0]=='A'&&sb[1]=='N'&&sb[2]=='D'&&sb[3]=='R'&&
						    sb[4]=='O'&&sb[5]=='I'&&sb[6]=='D'&&sb[7]=='!') {
							fd_puts(cfd, " [ANDROID!]");
						}
					}
					/* Skip LBA 1, read LBA 2 (offset 0x400) */
					if (sys_read(pfd, sb, 512) == 512 && sys_read(pfd, sb, 512) == 512) {
						if ((sb[0]=='H' && (sb[1]=='+' || sb[1]=='X')) ||
						    (sb[0]=='B' && sb[1]=='D')) {
							fd_puts(cfd, " [HFS+]");
						} else if (sb[0x38] == 0x53 && sb[0x39] == 0xEF) {
							fd_puts(cfd, " [ext4]");
						}
					}
					sys_close(pfd);
				}
			}
			fd_puts(cfd, "\n");
		}
	}
	sys_close(fd);
}

static void cmd_hd(int cfd, const char *arg)
{
	char path[128];
	const char *sp = arg;
	while (*sp == ' ') sp++;
	if (!*sp) {
		fd_puts(cfd, "usage: hd <path> [len] [off]\n");
		return;
	}
	size_t pi = 0;
	while (*sp && *sp != ' ' && pi + 1 < sizeof(path)) path[pi++] = *sp++;
	path[pi] = '\0';

	while (*sp == ' ') sp++;
	uint64_t req_len = *sp ? parse_u64(sp) : 256;
	if (req_len == 0) req_len = 256;
	if (req_len > 2048) req_len = 2048;

	while (*sp && *sp != ' ') sp++;
	while (*sp == ' ') sp++;
	uint64_t off = *sp ? parse_u64(sp) : 0;

	int fd = sys_open(path, O_RDONLY, 0);
	if (fd < 0) {
		fd_puts(cfd, "hd: open failed (err="); fd_putu64(cfd, (uint64_t)(-fd)); fd_puts(cfd, ")\n");
		return;
	}
	if (off > 0) {
		long lrc = syscall6(SYS_lseek, fd, (long)off, 0, 0, 0, 0);
		if (lrc < 0) {
			fd_puts(cfd, "hd: lseek failed (err="); fd_putu64(cfd, (uint64_t)(-lrc)); fd_puts(cfd, ")\n");
			sys_close(fd);
			return;
		}
	}
	uint8_t buf[2048];
	long n = sys_read(fd, buf, (size_t)req_len);
	sys_close(fd);
	if (n <= 0) {
		fd_puts(cfd, "hd: read returned "); fd_putu64(cfd, (uint64_t)(n < 0 ? -n : 0)); fd_puts(cfd, "\n");
		return;
	}
	for (long row = 0; row < n; row += 16) {
		fd_puthex(cfd, off + (uint64_t)row, 8);
		fd_puts(cfd, ": ");
		for (long col = 0; col < 16; col++) {
			if (row + col < n) {
				fd_puthex(cfd, buf[row + col], 2);
				fd_puts(cfd, " ");
			} else {
				fd_puts(cfd, "   ");
			}
		}
		fd_puts(cfd, " |");
		for (long col = 0; col < 16 && row + col < n; col++) {
			uint8_t c = buf[row + col];
			char outc = (c >= 0x20 && c <= 0x7e) ? (char)c : '.';
			sys_write(cfd, &outc, 1);
		}
		fd_puts(cfd, "|\n");
	}
}

static void cmd_uptime(int cfd)
{
	int mib[2] = { CTL_KERN, 21 }; /* KERN_BOOTTIME */
	struct xnu_timeval bt = { 0, 0, 0 };
	size_t len = sizeof(bt);
	uint64_t now_us = xnu_now_us();
	uint64_t sec = now_us / 1000000ULL;
	if (sys_sysctl(mib, 2, &bt, &len, NULL, 0) == 0 && bt.tv_sec > 0) {
		uint64_t bt_us = (uint64_t)bt.tv_sec * 1000000ULL + (uint64_t)bt.tv_usec;
		if (now_us >= bt_us) sec = (now_us - bt_us) / 1000000ULL;
	}
	fd_puts(cfd, "uptime: "); fd_putu64(cfd, sec); fd_puts(cfd, "s\n");
}

static void cmd_reboot(int cfd)
{
	fd_puts(cfd, "reboot: issuing reboot(2)...\n");
	(void)syscall6(55, 0, 0, 0, 0, 0, 0);   /* SYS_reboot, RB_AUTOBOOT */
	for (;;) { }
}

static void handle_client(int cfd, int con_fd)
{
	char line[256];
	fd_puts(cfd, "Welcome to sweet-sh on Nokia 7.2 (XNU arm64). Type 'help'.\n");
	for (;;) {
		fd_puts(cfd, "ddv-xnu# ");
		size_t pos = 0;
		while (pos + 1 < sizeof(line)) {
			char ch;
			long r = sys_read(cfd, &ch, 1);
			if (r <= 0) return;
			if (ch == '\r') continue;
			if (ch == '\n') break;
			line[pos++] = ch;
		}
		line[pos] = '\0';
		if (pos == 0) continue;

		if (scmp(line, "exit") == 0 || scmp(line, "quit") == 0) {
			fd_puts(cfd, "bye\n");
			return;
		} else if (scmp(line, "help") == 0) {
			fd_puts(cfd,
				"Commands:\n"
				"  fastfetch        - render fastfetch on phone screen & shell\n"
				"  fb <msg>         - print message on phone framebuffer console\n"
				"  ls [path]        - list directory (default /)\n"
				"  cat <path>       - read file\n"
				"  stat <path>      - stat file/device node\n"
				"  cpufreq [0|1|2]  - get/set SDM660 cpufreq mode (0=off, 1=dyn, 2=max)\n"
				"  bench            - run 100M-iter CPU benchmark (gettimeofday)\n"
				"  dmesg [new|N]    - dump full boot log, unread delta, or last N bytes\n"
				"  hd <path> [n] [off] - hex dump file or device node (default 256B @ 0)\n"
			"  gpt              - list GPT partitions on /dev/rdisk0\n"
				"  emmc [m] [w] [clr]  - run eMMC probe (mode 0|1, width 1|8, vspec_clr)\n"
				"  reg <off> [val]     - read/write SDHC1 (0..fff) or GCC (1000..1fff)\n"
				"  uptime              - show seconds since boot\n"
				"  reboot              - reboot the device (reboot(2))\n"
				"  sysctl <name|a.b>   - query named OID or numeric MIB (e.g. kern.bootargs)\n"
				"  mem <hex> [n]    - dump n 32-bit words at virtual address\n"
				"  exit             - close session (PID 1 stays alive)\n");
		} else if (scmp(line, "fastfetch") == 0 || scmp(line, "neofetch") == 0) {
			print_fastfetch(con_fd);
			print_fastfetch(cfd);
		} else if (sncmp(line, "fb ", 3) == 0) {
			fd_puts(con_fd, "[host] ");
			fd_puts(con_fd, line + 3);
			fd_puts(con_fd, "\n");
			fd_puts(cfd, "sent to /dev/console\n");
		} else if (scmp(line, "ls") == 0) {
			cmd_ls(cfd, "/");
		} else if (sncmp(line, "ls ", 3) == 0) {
			cmd_ls(cfd, line + 3);
		} else if (sncmp(line, "cat ", 4) == 0) {
			cmd_cat(cfd, line + 4);
		} else if (sncmp(line, "stat ", 5) == 0) {
			cmd_stat(cfd, line + 5);
		} else if (sncmp(line, "reg", 3) == 0) {
			cmd_reg(cfd, line+3);
		} else if (sncmp(line, "hd ", 3) == 0) {
			cmd_hd(cfd, line + 3);
		} else if (scmp(line, "uptime") == 0) {
			cmd_uptime(cfd);
		} else if (scmp(line, "reboot") == 0) {
			cmd_reboot(cfd);
		} else if (scmp(line, "gpt") == 0 || sncmp(line, "gpt ", 4) == 0) {
			cmd_gpt(cfd, line + 3);
		} else if (sncmp(line, "emmc", 4) == 0) {
			cmd_emmc(cfd, line+4);
		} else if (scmp(line, "dmesg") == 0) {
			cmd_dmesg(cfd, line + 5);
		} else if (scmp(line, "bench") == 0) {
			cmd_bench(cfd);
		} else if (scmp(line, "cpufreq") == 0) {
			cmd_cpufreq(cfd, "");
		} else if (sncmp(line, "cpufreq ", 8) == 0) {
			cmd_cpufreq(cfd, line + 8);
		} else if (sncmp(line, "sysctl ", 7) == 0) {
			cmd_sysctl(cfd, line + 7);
		} else if (sncmp(line, "mem ", 4) == 0) {
			const char *p = line + 4;
			uint64_t addr = parse_u64(p);
			while (*p && *p != ' ') p++;
			while (*p == ' ') p++;
			uint64_t cnt = *p ? parse_u64(p) : 4;
			if (cnt > 64) cnt = 64;
			volatile uint32_t *ptr = (volatile uint32_t *)(uintptr_t)addr;
			for (uint64_t i = 0; i < cnt; i++) {
				fd_puts(cfd, "0x"); fd_puthex(cfd, addr + i * 4, 16);
				fd_puts(cfd, ": 0x"); fd_puthex(cfd, ptr[i], 8);
				fd_puts(cfd, "\n");
			}
		} else {
			fd_puts(cfd, "unknown command (try 'help')\n");
		}
	}
}

void sweet_main(void)
{
	int con = sys_open("/dev/console", O_RDWR, 0);
	if (con < 0) {
		for (;;) {}
	}

	print_fastfetch(con);

	int srv = sys_socket(AF_INET, SOCK_STREAM, 0);
	if (srv < 0) {
		fd_puts(con, "sweet-sh: socket() failed\n");
		for (;;) {
			struct xnu_timeval tv = { 10, 0, 0 };
			sys_select(0, NULL, NULL, NULL, &tv);
		}
	}

	int one = 1;
	sys_setsockopt(srv, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));

	struct xnu_sockaddr_in sa;
	memset(&sa, 0, sizeof(sa));
	sa.sin_len = sizeof(sa);
	sa.sin_family = AF_INET;
	sa.sin_port = __builtin_bswap16(2323);
	sa.sin_addr = 0;

	if (sys_bind(srv, &sa, sizeof(sa)) < 0 || sys_listen(srv, 2) < 0) {
		fd_puts(con, "sweet-sh: bind/listen failed\n");
	} else {
		fd_puts(con, "sweet-sh: listening on 192.168.7.2:2323\n");
	}

	for (;;) {
		struct xnu_sockaddr_in peer;
		uint32_t plen = sizeof(peer);
		int cfd = sys_accept(srv, &peer, &plen);
		if (cfd >= 0) {
			fd_puts(con, "sweet-sh: client connected\n");
			handle_client(cfd, con);
			sys_close(cfd);
			fd_puts(con, "sweet-sh: client disconnected\n");
		} else {
			struct xnu_timeval tv = { 1, 0, 0 };
			sys_select(0, NULL, NULL, NULL, &tv);
		}
	}
}
