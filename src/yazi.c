#define _POSIX_C_SOURCE 200809L

#include "yazi.h"

#ifdef HAVE_YAZI

#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

void yazi_notify_exit(const char *path) {
  const char *yazi_id = getenv("YAZI_ID");
  if (yazi_id == nullptr || yazi_id[0] == '\0' || path == nullptr || path[0] == '\0') { return; }

  char cwd[4096] = {};
  char absolute[8192] = {};
  const char *target = path;
  if (path[0] != '/') {
    if (getcwd(cwd, sizeof(cwd)) == nullptr) { return; }
    const size_t cwd_length = strlen(cwd);
    const size_t path_length = strlen(path);
    if (cwd_length + 1 + path_length >= sizeof(absolute)) { return; }
    memcpy(absolute, cwd, cwd_length);
    absolute[cwd_length] = '/';
    memcpy(absolute + cwd_length + 1, path, path_length + 1);
    target = absolute;
  }

  const pid_t child = fork();
  if (child < 0) { return; }
  if (child == 0) {
    const int devnull = open("/dev/null", O_WRONLY);
    if (devnull >= 0) {
      dup2(devnull, STDOUT_FILENO);
      dup2(devnull, STDERR_FILENO);
      if (devnull > STDERR_FILENO) { close(devnull); }
    }
    char *const arguments[] = {
        (char *)"ya", (char *)"pub-to", (char *)yazi_id, (char *)"big-eye-ended", (char *)"--list", (char *)target, nullptr,
    };
    execvp(arguments[0], arguments);
    _exit(127);
  }

  while (waitpid(child, nullptr, 0) < 0 && errno == EINTR) {}
}

#else

void yazi_notify_exit(const char *path) { (void)path; }

#endif
