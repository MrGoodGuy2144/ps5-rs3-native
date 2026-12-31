#include <arpa/inet.h>
#include <fcntl.h>
#include <netdb.h>
#include <poll.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>
static int ls;
static void* srv(void* p) { int c = accept(ls, 0, 0); char b[64]; ssize_t n; while ((n = recv(c, b, 64, 0)) > 0) send(c, b, n, 0); close(c); return 0; }
int main(void) { struct sockaddr_in a = {.sin_family = AF_INET, .sin_addr.s_addr = htonl(INADDR_LOOPBACK)}; socklen_t n = sizeof a; int one = 1;
  ls = socket(AF_INET, SOCK_STREAM, 0); setsockopt(ls, SOL_SOCKET, SO_REUSEADDR, &one, 4); bind(ls, (void*)&a, n); listen(ls, 1); getsockname(ls, (void*)&a, &n);
  pthread_t t; pthread_create(&t, 0, srv, 0); int s = socket(AF_INET, SOCK_STREAM, 0); char port[8]; sprintf(port, "%d", ntohs(a.sin_port));
  struct addrinfo h = {.ai_family = AF_INET, .ai_socktype = SOCK_STREAM}, *r; int e = getaddrinfo("127.0.0.1", port, &h, &r); printf("resolve %d\n", e);
  e = connect(s, r->ai_addr, r->ai_addrlen); freeaddrinfo(r); fcntl(s, F_SETFL, O_NONBLOCK); send(s, "hello", 5, 0); struct pollfd p = {s, POLLIN};
  printf("connect %d poll %d\n", e, poll(&p, 1, 5000)); char b[16] = ""; ssize_t g = recv(s, b, 15, 0); printf("got %zd %s\n", g, b); close(s); pthread_join(t, 0); return 0; }
