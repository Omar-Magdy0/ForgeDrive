#include "Dvp.h"
#include <cerrno>
#include <cstdlib>
#include <fcntl.h>
#include <initializer_list>
#include <poll.h>
#include <unistd.h>
bool Io_Init() {
  for (int fd : {STDIN_FILENO, STDOUT_FILENO}) {
    const int flags = fcntl(fd, F_GETFL);
    if (flags < 0 || fcntl(fd, F_SETFL, flags | O_NONBLOCK) < 0) return false;
  }
  return true;
}
void   Io_Flush() {}
size_t Io_Available() {
  pollfd input{STDIN_FILENO, POLLIN, 0};
  return poll(&input, 1, 0) > 0 && (input.revents & POLLIN) ? 1 : 0;
}
size_t Io_Read(void* data, size_t size) {
  if (!size) return 0;
  const auto count = read(STDIN_FILENO, data, size);
  if (count == 0) std::exit(0);
  if (count < 0 && errno != EAGAIN && errno != EINTR) std::exit(1);
  return count > 0 ? count : 0;
}
size_t Io_Write(const void* data, size_t size) {
  const auto count = write(STDOUT_FILENO, data, size);
  return count > 0 ? count : 0;
}
