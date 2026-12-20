#include <arpa/inet.h>
#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <errno.h>
#include <error.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <sys/epoll.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <thread>
#include <unistd.h>

typedef u_int64_t message_num;
const int one = 1;
int udp_sock;
int next_hop_sock;

struct message {
  u_int8_t type; // 'T' or 'A'
  message_num number;
};

std::atomic<bool> ack_received = false;
std::atomic<u_int64_t> private_token = 0;

uint16_t read_port(char *txt) {
  char *ptr;
  auto port = strtol(txt, &ptr, 10);
  if (*ptr != 0 || port < 1 || (port > ((1 << 16) - 1)))
    error(1, 0, "illegal argument %s", txt);
  return port;
}

int easy_connect(const char *host, const char *port) {
  int sfd, s;
  struct addrinfo hints;
  struct addrinfo *result, *rp;

  memset(&hints, 0, sizeof(hints));
  hints.ai_family = AF_UNSPEC;
  hints.ai_socktype = SOCK_DGRAM;
  hints.ai_flags = 0;
  hints.ai_protocol = 0;

  s = getaddrinfo(host, port, &hints, &result);
  if (s != 0) {
    fprintf(stderr, "getaddrinfo: %s\n", gai_strerror(s));
    exit(EXIT_FAILURE);
  }

  for (rp = result; rp != NULL; rp = rp->ai_next) {
    sfd = socket(rp->ai_family, rp->ai_socktype, rp->ai_protocol);
    if (sfd == -1)
      continue;

    if (connect(sfd, rp->ai_addr, rp->ai_addrlen) != -1)
      break;

    close(sfd);
  }

  freeaddrinfo(result);

  if (rp == NULL) {
    error(1, 0, "Failed to connect");
  }

  return sfd;
}

void on_ack_received(message ack) {}

void on_token_received(message token) {}

uint send_token(message_num token) { return 0; }

void sending_token() {
  ack_received = false;
  while (!ack_received) {
    send_token(private_token);
  }
}

void init() {
  private_token = 1;
  sending_token();
}

int setup_listen_sock(uint16_t listen_port) {
  int res;
  int udp_sock = socket(PF_INET, SOCK_DGRAM, 0);
  if (udp_sock < 0) {
    perror("socket(UDP)");
    exit(1);
  }

  res = setsockopt(udp_sock, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
  if (res == -1) {
    perror("setsockopt(UDP SO_REUSEADDR)");
    exit(1);
  }

  struct sockaddr_in la;
  memset(&la, 0, sizeof(la));
  la.sin_family = AF_INET;
  la.sin_port = htons(listen_port);
  la.sin_addr.s_addr = htonl(INADDR_ANY);

  if (bind(udp_sock, (struct sockaddr *)&la, sizeof(la)) < 0) {
    perror("bind(UDP)");
    exit(1);
  }
  return udp_sock;
}

int main(int argc, char **argv) {
  setbuf(stdout, NULL);
  setbuf(stderr, NULL);
  int res;

  if (argc < 4 || argc > 5)
    error(1, 0,
          "Usage: %s <listen_port> <next_host_name_or_ipv4> <next_host_port> "
          "[--init]",
          argv[0]);
  const auto listen_port = read_port(argv[1]);
  const auto next_host_name = argv[2];
  const auto next_host_port = argv[3];
  const bool init = (argc == 5);

  printf("[INFO] Starting service...\n");
  udp_sock = setup_listen_sock(listen_port);

  sleep(5);
  // TODO: defer connect
  next_hop_sock = easy_connect(next_host_name, next_host_port);

  close(udp_sock);
  close(next_hop_sock);
}