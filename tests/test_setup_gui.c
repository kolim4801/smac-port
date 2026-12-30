#define _XOPEN_SOURCE 700
#ifdef _WIN32
int main(void) { return 77; }
#else
#include <errno.h>
#include <fcntl.h>
#include <ftw.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
static char sandbox[4096];
static int remove_entry(const char *p, const struct stat *s, int t, struct FTW *f)
{ (void)s; (void)t; (void)f; return remove(p); }
static void cleanup(void) { if (*sandbox) (void)nftw(sandbox, remove_entry, 32, FTW_DEPTH | FTW_PHYS); }
static int join(char *out, size_t cap, const char *base, const char *name)
{ int n = snprintf(out, cap, "%s/%s", base, name); return n >= 0 && (size_t)n < cap; }
static int run(char *const args[], const char *output)
{
    pid_t pid = fork(); int status;
    if (pid < 0) return 0;
    if (!pid) { if (output) { int fd = open(output, O_WRONLY | O_CREAT | O_TRUNC, 0600); if (fd < 0 || dup2(fd, 1) < 0) _exit(127); close(fd); } execv(args[0], args); _exit(127); }
    while (waitpid(pid, &status, 0) < 0) if (errno != EINTR) return 0;
    return WIFEXITED(status) && WEXITSTATUS(status) == 0;
}
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "setup test line %d: %s\n", __LINE__, #x); return 1; } } while (0)
int main(int argc, char **argv)
{
    const char *tmp = getenv("TMPDIR");
    char data[4096], prefix[4096], path[4096], output[4096], buf[4096]; FILE *f; size_t n;
    CHECK(argc == 2); if (!tmp || !*tmp) tmp = "/srv/storage/tmp";
    CHECK(snprintf(sandbox, sizeof sandbox, "%s/smac-setup-XXXXXX", tmp) < (int)sizeof sandbox);
    CHECK(mkdtemp(sandbox) != NULL); CHECK(atexit(cleanup) == 0);
    CHECK(setenv("HOME", sandbox, 1) == 0); CHECK(setenv("SDL_VIDEODRIVER", "dummy", 1) == 0);
    CHECK(join(output, sizeof output, sandbox, "version"));
    { char *args[] = { argv[1], "--version", NULL }; CHECK(run(args, output)); }
    f = fopen(output, "r"); CHECK(f); n = fread(buf, 1, sizeof buf - 1, f); CHECK(!ferror(f)); CHECK(fclose(f) == 0); buf[n] = 0; CHECK(strstr(buf, "1.0.4"));
    CHECK(join(data, sizeof data, sandbox, "app")); CHECK(mkdir(data, 0700) == 0);
    CHECK(join(path, sizeof path, data, "ALPHA.TXT")); f = fopen(path, "w"); CHECK(f); CHECK(fclose(f) == 0);
    CHECK(join(prefix, sizeof prefix, sandbox, "prefix")); CHECK(mkdir(prefix, 0700) == 0);
    CHECK(join(path, sizeof path, prefix, "smacport.ini")); f = fopen(path, "w"); CHECK(f);
    CHECK(fputs("; keep comment\n[video]\nwidth=1\ncustom=keep\n[other]\nkey=value\n[game]\nsmart_ai=true\n", f) >= 0); CHECK(fclose(f) == 0);
    { char *args[] = { argv[1], "--auto-install", "--source", sandbox, "--prefix", prefix, "--no-shortcuts", "--opt", "window_mode=1280x720", NULL }; CHECK(run(args, NULL)); }
    f = fopen(path, "r"); CHECK(f); n = fread(buf, 1, sizeof buf - 1, f); CHECK(!ferror(f)); CHECK(fclose(f) == 0); buf[n] = 0;
    CHECK(strstr(buf, "; keep comment\n")); CHECK(strstr(buf, "custom=keep\n")); CHECK(strstr(buf, "[other]\nkey=value\n"));
    CHECK(strstr(buf, "width=1280\n")); CHECK(strstr(buf, "height=720\n")); CHECK(strstr(buf, "smart_ai=false\n")); CHECK(strstr(buf, "bugfix_rules=true\n"));
    f = fopen(path, "w"); CHECK(f); for (n = 0; n < 65537; ++n) CHECK(fputc('x', f) != EOF); CHECK(fclose(f) == 0);
    { char *args[] = { argv[1], "--auto-install", "--source", sandbox, "--prefix", prefix, "--no-shortcuts", NULL }; CHECK(!run(args, NULL)); }
    { struct stat st; CHECK(stat(path, &st) == 0); CHECK(st.st_size == 65537); }
    return 0;
}
#endif
