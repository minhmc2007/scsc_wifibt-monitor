#define _GNU_SOURCE
#include <arpa/inet.h>
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <linux/if_ether.h>
#include <net/if.h>
#include <netinet/in.h>
#include <netpacket/packet.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define DEFAULT_IFACE "wlan0"
#define DEFAULT_CHANNEL "132"
#define DEFAULT_SECONDS 3
#define STATE_FILE "/tmp/scscmon.state"
#define MAX_PIDS 32

struct mon_state {
	char iface[IFNAMSIZ];
	pid_t pids[MAX_PIDS];
	int npids;
};

static volatile sig_atomic_t g_signal;

static void on_signal(int sig)
{
	g_signal = sig;
}

static int run_capture(char *const argv[], char *out, size_t outsz)
{
	int p[2];
	pid_t pid;
	int status = 0;
	size_t used = 0;

	if (pipe(p) < 0)
		return -1;
	pid = fork();
	if (pid < 0) {
		close(p[0]);
		close(p[1]);
		return -1;
	}
	if (pid == 0) {
		close(p[0]);
		dup2(p[1], STDOUT_FILENO);
		close(p[1]);
		execvp(argv[0], argv);
		_exit(127);
	}
	close(p[1]);
	if (out && outsz)
		out[0] = '\0';
	for (;;) {
		char buf[512];
		ssize_t n = read(p[0], buf, sizeof(buf));

		if (n <= 0)
			break;
		if (out && used + 1 < outsz) {
			size_t copy = (size_t)n;

			if (copy > outsz - 1 - used)
				copy = outsz - 1 - used;
			memcpy(out + used, buf, copy);
			used += copy;
		}
	}
	close(p[0]);
	while (waitpid(pid, &status, 0) < 0 && errno == EINTR)
		;
	if (out && outsz)
		out[used] = '\0';
	if (WIFEXITED(status))
		return WEXITSTATUS(status);
	return 128;
}

static int run_cmd(char *const argv[])
{
	pid_t pid = fork();
	int status = 0;

	if (pid < 0)
		return -1;
	if (pid == 0) {
		execvp(argv[0], argv);
		_exit(127);
	}
	while (waitpid(pid, &status, 0) < 0 && errno == EINTR)
		;
	if (WIFEXITED(status))
		return WEXITSTATUS(status);
	return 128;
}

static int read_text(const char *path, char *buf, size_t size)
{
	int fd = open(path, O_RDONLY);
	ssize_t n;
	size_t used = 0;

	if (fd < 0)
		return -1;
	while (used + 1 < size) {
		n = read(fd, buf + used, size - 1 - used);
		if (n < 0) {
			if (errno == EINTR)
				continue;
			close(fd);
			return -1;
		}
		if (n == 0)
			break;
		used += (size_t)n;
	}
	close(fd);
	buf[used] = '\0';
	while (used > 0 && (buf[used - 1] == '\n' || buf[used - 1] == '\r'))
		buf[--used] = '\0';
	return 0;
}

static int read_int(const char *path)
{
	char buf[64];
	int value;

	if (read_text(path, buf, sizeof(buf)) != 0)
		return -1;
	if (sscanf(buf, "%d", &value) != 1)
		return -1;
	return value;
}

static int param_int(const char *name)
{
	char path[256];

	snprintf(path, sizeof(path), "/sys/module/scsc_wlan/parameters/%s", name);
	return read_int(path);
}

static int helper_loaded(void)
{
	FILE *f = fopen("/proc/modules", "r");
	char line[512];

	if (!f)
		return 0;
	while (fgets(line, sizeof(line), f)) {
		if (strncmp(line, "mon_helper ", 11) == 0) {
			fclose(f);
			return 1;
		}
	}
	fclose(f);
	return 0;
}

static int get_iface_type(const char *iface, char *out, size_t outsz)
{
	char buf[4096];
	char *argv[] = {"iw", "dev", (char *)iface, "info", NULL};
	char *p;
	size_t i = 0;

	if (run_capture(argv, buf, sizeof(buf)) != 0)
		return -1;
	p = strstr(buf, "type ");
	if (!p)
		return -1;
	p += 5;
	while (*p && *p != '\n' && *p != '\r' && *p != ' ' && *p != '\t' &&
	       i + 1 < outsz)
		out[i++] = *p++;
	out[i] = '\0';
	return i ? 0 : -1;
}

static int iface_connected(const char *iface)
{
	char buf[4096];
	char *argv[] = {"iw", "dev", (char *)iface, "link", NULL};

	if (run_capture(argv, buf, sizeof(buf)) != 0)
		return 0;
	return strstr(buf, "Connected to") != NULL;
}

static int iface_exists(const char *iface)
{
	char path[256];
	struct stat st;

	snprintf(path, sizeof(path), "/sys/class/net/%s", iface);
	return stat(path, &st) == 0;
}

static int find_pids(const char *comm, struct mon_state *st)
{
	DIR *dir = opendir("/proc");
	struct dirent *ent;

	if (!dir)
		return -1;
	while ((ent = readdir(dir)) != NULL) {
		char path[128];
		char name[128];
		pid_t pid;
		int i, seen = 0;

		if (!isdigit((unsigned char)ent->d_name[0]))
			continue;
		pid = (pid_t)atoi(ent->d_name);
		snprintf(path, sizeof(path), "/proc/%d/comm", pid);
		if (read_text(path, name, sizeof(name)) != 0)
			continue;
		if (strcmp(name, comm) != 0)
			continue;
		for (i = 0; i < st->npids; i++) {
			if (st->pids[i] == pid) {
				seen = 1;
				break;
			}
		}
		if (!seen && st->npids < MAX_PIDS)
			st->pids[st->npids++] = pid;
	}
	closedir(dir);
	return 0;
}

static void signal_pids(struct mon_state *st, int sig)
{
	int i;

	for (i = 0; i < st->npids; i++) {
		if (kill(st->pids[i], sig) < 0 && errno != ESRCH)
			fprintf(stderr, "warning: signal %d to pid %d failed: %s\n",
				sig, st->pids[i], strerror(errno));
	}
}

static int save_state(struct mon_state *st)
{
	FILE *f = fopen(STATE_FILE, "w");
	int i;

	if (!f)
		return -1;
	fprintf(f, "iface %s\n", st->iface);
	for (i = 0; i < st->npids; i++)
		fprintf(f, "pid %d\n", st->pids[i]);
	fclose(f);
	return 0;
}

static int load_state(struct mon_state *st)
{
	FILE *f;
	char line[256];

	memset(st, 0, sizeof(*st));
	f = fopen(STATE_FILE, "r");
	if (!f)
		return 0;
	while (fgets(line, sizeof(line), f)) {
		char name[IFNAMSIZ];
		int pid;

		if (sscanf(line, "iface %15s", name) == 1) {
			snprintf(st->iface, sizeof(st->iface), "%s", name);
		} else if (sscanf(line, "pid %d", &pid) == 1) {
			if (st->npids < MAX_PIDS)
				st->pids[st->npids++] = (pid_t)pid;
		}
	}
	fclose(f);
	return st->iface[0] != '\0';
}

static int unload_wonder(void)
{
	char *rmmod[] = {"rmmod", "wonder", NULL};
	int refcnt;

	if (access("/sys/module/wonder", F_OK) != 0) {
		printf("wonder module not loaded\n");
		return 0;
	}
	refcnt = read_int("/sys/module/wonder/refcnt");
	if (refcnt != 0) {
		fprintf(stderr, "error: wonder refcnt=%d, not unloading\n", refcnt);
		return -1;
	}
	if (run_cmd(rmmod) != 0) {
		fprintf(stderr, "error: rmmod wonder failed\n");
		return -1;
	}
	printf("unloaded wonder module\n");
	return 0;
}

static int data_ok_once(const char *iface)
{
	int fd = socket(AF_INET, SOCK_STREAM | SOCK_NONBLOCK, 0);
	struct sockaddr_in sa;
	struct pollfd pfd;
	int err = 0;
	socklen_t len = sizeof(err);

	if (fd < 0)
		return 0;
	if (setsockopt(fd, SOL_SOCKET, SO_BINDTODEVICE, iface,
		       (socklen_t)strlen(iface) + 1) < 0) {
		close(fd);
		return 0;
	}
	memset(&sa, 0, sizeof(sa));
	sa.sin_family = AF_INET;
	sa.sin_port = htons(53);
	inet_pton(AF_INET, "8.8.8.8", &sa.sin_addr);
	if (connect(fd, (struct sockaddr *)&sa, sizeof(sa)) == 0) {
		close(fd);
		return 1;
	}
	if (errno != EINPROGRESS) {
		close(fd);
		return 0;
	}
	pfd.fd = fd;
	pfd.events = POLLOUT;
	pfd.revents = 0;
	if (poll(&pfd, 1, 1000) > 0 &&
	    getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &len) == 0 && err == 0) {
		close(fd);
		return 1;
	}
	close(fd);
	return 0;
}

static int wait_connected(const char *iface, int seconds)
{
	int i;

	for (i = 0; i < seconds * 2; i++) {
		if (iface_connected(iface))
			return 0;
		usleep(500000);
	}
	return -1;
}

static int wait_data(const char *iface, int seconds)
{
	int i;

	for (i = 0; i < seconds; i++) {
		if (data_ok_once(iface))
			return 0;
		sleep(1);
	}
	return -1;
}

static void print_check(const char *iface)
{
	char path[256];
	char phy[64] = "-";
	char driver[64] = "-";
	char chipset[64] = "-";
	char type[32] = "unknown";
	char oper[32] = "unknown";
	char linkbuf[PATH_MAX];
	ssize_t n;
	struct mon_state st;

	snprintf(path, sizeof(path), "/sys/class/net/%s/phy80211/name", iface);
	read_text(path, phy, sizeof(phy));
	snprintf(path, sizeof(path), "/sys/class/net/%s/device/driver", iface);
	n = readlink(path, linkbuf, sizeof(linkbuf) - 1);
	if (n > 0) {
		char *slash;

		linkbuf[n] = '\0';
		slash = strrchr(linkbuf, '/');
		snprintf(driver, sizeof(driver), "%s", slash ? slash + 1 : linkbuf);
	}
	snprintf(path, sizeof(path), "/sys/class/net/%s/device/of_node/name", iface);
	read_text(path, chipset, sizeof(chipset));
	snprintf(path, sizeof(path), "/sys/class/net/%s/operstate", iface);
	read_text(path, oper, sizeof(oper));
	get_iface_type(iface, type, sizeof(type));

	printf("PHY\tInterface\tDriver\tChipset\n");
	printf("%s\t%s\t%s\t%s\n\n", phy, iface, driver, chipset);
	printf("Interface %s: type=%s connected=%s operstate=%s\n", iface, type,
	       iface_connected(iface) ? "yes" : "no", oper);
	printf("monitor_vif_num=%d monitor_vif_set=%d helper=%s\n",
	       param_int("monitor_vif_num"), param_int("monitor_vif_set"),
	       helper_loaded() ? "loaded" : "unloaded");
	memset(&st, 0, sizeof(st));
	find_pids("wpa_supplicant", &st);
	printf("wpa_supplicant pids:");
	if (st.npids == 0)
		printf(" none");
	else {
		int i;

		for (i = 0; i < st.npids; i++)
			printf(" %d", st.pids[i]);
	}
	printf("\n");
	memset(&st, 0, sizeof(st));
	find_pids("wificond", &st);
	printf("wificond pids:");
	if (st.npids == 0)
		printf(" none");
	else {
		int i;

		for (i = 0; i < st.npids; i++)
			printf(" %d", st.pids[i]);
	}
	printf("\n");
	if (access(STATE_FILE, F_OK) == 0)
		printf("state=%s\n", STATE_FILE);
}

static const char *module_path(void)
{
	static char path[PATH_MAX];
	const char *env = getenv("SCSCMON_MODULE");
	ssize_t n;
	char *slash;

	if (env && env[0])
		return env;
	n = readlink("/proc/self/exe", path, sizeof(path) - 1);
	if (n > 0) {
		path[n] = '\0';
		slash = strrchr(path, '/');
		if (slash) {
			snprintf(slash + 1, (size_t)(sizeof(path) - (slash + 1 - path)),
				 "mon_helper.ko");
			if (access(path, R_OK) == 0)
				return path;
		}
	}
	return NULL;
}

static int restore_state(struct mon_state *st, int wait_net)
{
	char *down[] = {"ip", "link", "set", st->iface, "down", NULL};
	char *type[] = {"iw", "dev", st->iface, "set", "type", "managed", NULL};
	char *rmmod[] = {"rmmod", "mon_helper", NULL};
	char *up[] = {"ip", "link", "set", st->iface, "up", NULL};
	int rc = 0;

	printf("Restoring %s...\n", st->iface);
	if (run_cmd(down) != 0) {
		fprintf(stderr, "warning: ip link down failed\n");
		rc = -1;
	}
	if (run_cmd(type) != 0) {
		fprintf(stderr, "warning: setting type managed failed\n");
		rc = -1;
	}
	if (helper_loaded() && run_cmd(rmmod) != 0) {
		fprintf(stderr, "warning: rmmod mon_helper failed\n");
		rc = -1;
	}
	if (run_cmd(up) != 0) {
		fprintf(stderr, "warning: ip link up failed\n");
		rc = -1;
	}
	signal_pids(st, SIGCONT);
	if (wait_net) {
		if (wait_connected(st->iface, 60) != 0) {
			fprintf(stderr, "warning: %s did not reconnect\n", st->iface);
			rc = -1;
		} else if (wait_data(st->iface, 60) != 0) {
			fprintf(stderr, "warning: %s data check failed\n", st->iface);
			rc = -1;
		} else {
			printf("%s restored and data OK\n", st->iface);
		}
	}
	unlink(STATE_FILE);
	return rc;
}

static int monitor_start(const char *iface, const char *channel,
			 struct mon_state *st)
{
	char current[32];
	char *insmod[4];
	char *down[] = {"ip", "link", "set", (char *)iface, "down", NULL};
	char *type[] = {"iw", "dev", (char *)iface, "set", "type", "monitor", NULL};
	char *up[] = {"ip", "link", "set", (char *)iface, "up", NULL};
	char *setch[] = {"iw", "dev", (char *)iface, "set", "channel",
			 (char *)channel, NULL};
	const char *mod;

	memset(st, 0, sizeof(*st));
	snprintf(st->iface, sizeof(st->iface), "%s", iface);
	if (!iface_exists(iface)) {
		fprintf(stderr, "error: interface %s not found\n", iface);
		return -1;
	}
	if (get_iface_type(iface, current, sizeof(current)) != 0) {
		fprintf(stderr, "error: cannot read interface type\n");
		return -1;
	}
	if (strcmp(current, "managed") != 0) {
		fprintf(stderr, "error: %s type is %s, expected managed\n", iface,
			current);
		return -1;
	}
	if (helper_loaded()) {
		fprintf(stderr, "error: mon_helper already loaded\n");
		return -1;
	}
	if (param_int("monitor_vif_set") != 1) {
		fprintf(stderr, "error: monitor_vif_set must be 1\n");
		return -1;
	}
	mod = module_path();
	if (!mod) {
		fprintf(stderr, "error: cannot find mon_helper.ko (set SCSCMON_MODULE)\n");
		return -1;
	}
	find_pids("wpa_supplicant", st);
	find_pids("wificond", st);
	if (save_state(st) != 0) {
		fprintf(stderr, "error: cannot write %s\n", STATE_FILE);
		return -1;
	}
	signal_pids(st, SIGSTOP);
	insmod[0] = "insmod";
	insmod[1] = (char *)mod;
	insmod[2] = NULL;
	if (run_cmd(insmod) != 0) {
		fprintf(stderr, "error: insmod %s failed\n", mod);
		goto fail;
	}
	if (run_cmd(down) != 0) {
		fprintf(stderr, "error: ip link down failed\n");
		goto fail;
	}
	if (run_cmd(type) != 0) {
		fprintf(stderr, "error: setting monitor type failed\n");
		goto fail;
	}
	if (run_cmd(up) != 0) {
		fprintf(stderr, "error: ip link up failed\n");
		goto fail;
	}
	if (channel && channel[0] && run_cmd(setch) != 0) {
		fprintf(stderr, "error: setting channel %s failed\n", channel);
		goto fail;
	}
	printf("monitor mode enabled on %s (channel %s)\n", iface, channel);
	return 0;
fail:
	restore_state(st, 1);
	return -1;
}

static int capture_frames(const char *iface, int seconds, unsigned long *frames,
			  unsigned long *radiotap, unsigned long *beacons)
{
	int fd, ifindex;
	struct sockaddr_ll sll;
	struct pollfd pfd;
	char *buf;
	struct timespec start, now;
	unsigned long f = 0, r = 0, b = 0;

	*frames = 0;
	*radiotap = 0;
	*beacons = 0;
	ifindex = (int)if_nametoindex(iface);
	if (!ifindex) {
		fprintf(stderr, "error: if_nametoindex(%s) failed\n", iface);
		return -1;
	}
	fd = socket(AF_PACKET, SOCK_RAW, htons(ETH_P_ALL));
	if (fd < 0) {
		perror("socket(AF_PACKET)");
		return -1;
	}
	memset(&sll, 0, sizeof(sll));
	sll.sll_family = AF_PACKET;
	sll.sll_ifindex = ifindex;
	sll.sll_protocol = htons(ETH_P_ALL);
	if (bind(fd, (struct sockaddr *)&sll, sizeof(sll)) < 0) {
		perror("bind(AF_PACKET)");
		close(fd);
		return -1;
	}
	buf = malloc(65536);
	if (!buf) {
		close(fd);
		return -1;
	}
	pfd.fd = fd;
	pfd.events = POLLIN;
	clock_gettime(CLOCK_MONOTONIC, &start);
	while (!g_signal) {
		ssize_t n;
		int pr;

		clock_gettime(CLOCK_MONOTONIC, &now);
		if (now.tv_sec - start.tv_sec >= seconds)
			break;
		pfd.revents = 0;
		pr = poll(&pfd, 1, 200);
		if (pr <= 0 || !(pfd.revents & POLLIN))
			continue;
		n = recv(fd, buf, 65536, 0);
		if (n < 0) {
			if (errno == EINTR || errno == EAGAIN)
				continue;
			break;
		}
		f++;
		if (n >= 4 && buf[0] == 0) {
			unsigned int rtlen = (unsigned char)buf[2] |
					     ((unsigned int)(unsigned char)buf[3] << 8);

			if (rtlen >= 8 && rtlen < (unsigned int)n) {
				r++;
				if ((unsigned char)buf[rtlen] == 0x80)
					b++;
			}
		}
	}
	free(buf);
	close(fd);
	*frames = f;
	*radiotap = r;
	*beacons = b;
	return 0;
}

static void usage(const char *prog)
{
	fprintf(stderr,
		"Usage:\n"
		"  %s check [iface]\n"
		"  %s start [iface] [channel]\n"
		"  %s stop [iface]\n"
		"  %s test [iface] [channel] [seconds]\n"
		"  %s --unload-wonder [command ...]\n\n"
		"Default iface: %s, channel: %s, seconds: %d\n",
		prog, prog, prog, prog, prog, DEFAULT_IFACE, DEFAULT_CHANNEL,
		DEFAULT_SECONDS);
}

int main(int argc, char **argv)
{
	const char *cmd;
	const char *iface = DEFAULT_IFACE;
	const char *channel = DEFAULT_CHANNEL;
	int seconds = DEFAULT_SECONDS;
	int unload_w = 0;
	int i;

	for (i = 1; i < argc; i++) {
		if (strcmp(argv[i], "--unload-wonder") == 0) {
			int j;

			unload_w = 1;
			for (j = i; j < argc - 1; j++)
				argv[j] = argv[j + 1];
			argc--;
			i--;
		}
	}
	if (argc < 2) {
		if (unload_w)
			return unload_wonder() == 0 ? 0 : 1;
		usage(argv[0]);
		return 1;
	}
	cmd = argv[1];
	if (strcmp(cmd, "-h") == 0 || strcmp(cmd, "--help") == 0 ||
	    strcmp(cmd, "help") == 0) {
		usage(argv[0]);
		return 0;
	}
	if (unload_w && unload_wonder() != 0)
		return 1;
	if (strcmp(cmd, "check") == 0) {
		if (argc >= 3)
			iface = argv[2];
		if (!iface_exists(iface)) {
			fprintf(stderr, "error: interface %s not found\n", iface);
			return 1;
		}
		print_check(iface);
		return 0;
	}
	if (strcmp(cmd, "start") == 0) {
		struct mon_state st;

		if (argc >= 3)
			iface = argv[2];
		if (argc >= 4)
			channel = argv[3];
		return monitor_start(iface, channel, &st) == 0 ? 0 : 1;
	}
	if (strcmp(cmd, "stop") == 0) {
		struct mon_state st;
		int have = load_state(&st);

		if (!have) {
			memset(&st, 0, sizeof(st));
			if (argc >= 3)
				iface = argv[2];
			snprintf(st.iface, sizeof(st.iface), "%s", iface);
			find_pids("wpa_supplicant", &st);
			find_pids("wificond", &st);
		}
		if (!iface_exists(st.iface)) {
			fprintf(stderr, "error: interface %s not found\n", st.iface);
			return 1;
		}
		if (restore_state(&st, 1) != 0) {
			print_check(st.iface);
			return 1;
		}
		print_check(st.iface);
		return 0;
	}
	if (strcmp(cmd, "test") == 0) {
		struct mon_state st;
		unsigned long frames = 0, radiotap = 0, beacons = 0;
		int rc = 0;

		if (argc >= 3)
			iface = argv[2];
		if (argc >= 4)
			channel = argv[3];
		if (argc >= 5) {
			seconds = atoi(argv[4]);
			if (seconds <= 0) {
				fprintf(stderr, "error: invalid seconds\n");
				return 1;
			}
		}
		g_signal = 0;
		signal(SIGINT, on_signal);
		signal(SIGTERM, on_signal);
		signal(SIGHUP, on_signal);
		if (monitor_start(iface, channel, &st) != 0)
			return 1;
		if (!g_signal &&
		    capture_frames(iface, seconds, &frames, &radiotap, &beacons) != 0)
			rc = -1;
		if (!g_signal)
			printf("capture: frames=%lu radiotap=%lu beacons=%lu\n",
			       frames, radiotap, beacons);
		if (restore_state(&st, 1) != 0)
			rc = -1;
		print_check(st.iface);
		if (g_signal)
			return 128 + g_signal;
		return rc == 0 ? 0 : 1;
	}
	usage(argv[0]);
	return 1;
}
