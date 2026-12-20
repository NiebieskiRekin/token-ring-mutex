#include <arpa/inet.h>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <error.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <sys/epoll.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/timerfd.h>
#include <sys/types.h>
#include <unistd.h>

typedef u_int64_t message_num;
const int one = 1;
int udp_sock;
int next_hop_sock;
time_t last_sent_token = 0;
int timer_fd;
int res;

const int RETRY_TOKEN_EVERY_NS = 200000000;
const int MAX_EPOLL_EVENTS = 100;
// TODO: add max msg per s

int epollfd;
struct epoll_event ev, events[MAX_EPOLL_EVENTS];

struct message {
  u_int8_t type; // 'T' or 'A'
  message_num number;
};

bool ack_received = false;
u_int64_t private_token = 0;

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

uint send_ack(message_num ack) { return 0; }

void enqueue_timer() {
  ev.events = EPOLLIN;
  ev.data.fd = timer_fd;
  res = epoll_ctl(epollfd, EPOLL_CTL_ADD, timer_fd, &ev);
  if (res == -1) {
    perror("epoll_ctl(timer_fd)");
    exit(1);
  }
}

void dequeue_timer() {
  ev.events = EPOLLIN;
  ev.data.fd = timer_fd;
  res = epoll_ctl(epollfd, EPOLL_CTL_DEL, timer_fd, &ev);
  if (res == -1) {
    perror("epoll_ctl(timer_fd)");
    exit(1);
  }
}

void on_ack_received(message_num ack) {
  if (ack == private_token) {
    ack_received = true;
  } else if (ack > private_token) {
    ack_received = true;
    send_ack(ack);
  }
}

void critical_section() {};

uint send_token(message_num token) { return 0; }

void sending_token() {
  ack_received = false;
  send_token(private_token);
  last_sent_token = time(NULL);
  enqueue_timer();
}

void on_token_received(message_num token) {
  if (token <= private_token) {
    return;
  }

  ack_received = true;
  dequeue_timer();
  send_ack(token);

  critical_section();

  private_token = token + 1;
  sending_token();
}

void on_msg_received() {
  message msg;
  // TODO: receive message from udp_sock
  switch (msg.type) {
  case 'A':
    on_ack_received(msg.number);
    break;
  case 'T':
    on_token_received(msg.number);
    break;
  default:
    break; // ignore
  }
}

void init() {
  private_token = 1;
  sending_token();
}

int setup_listen_sock(uint16_t listen_port) {
  int udp_sock = socket(PF_INET, SOCK_DGRAM, 0);
  if (udp_sock < 0) {
    perror("socket(udp_sock)");
    exit(1);
  }

  res = setsockopt(udp_sock, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
  if (res == -1) {
    perror("setsockopt(udp_sock SO_REUSEADDR)");
    exit(1);
  }

  struct sockaddr_in la;
  memset(&la, 0, sizeof(la));
  la.sin_family = AF_INET;
  la.sin_port = htons(listen_port);
  la.sin_addr.s_addr = htonl(INADDR_ANY);

  if (bind(udp_sock, (struct sockaddr *)&la, sizeof(la)) < 0) {
    perror("bind(udp_sock)");
    exit(1);
  }
  return udp_sock;
}

void init_timer() {
  timer_fd = timerfd_create(CLOCK_MONOTONIC, TFD_NONBLOCK);
  if (timer_fd == -1) {
    perror("timerfd_create");
    exit(1);
  }
  struct itimerspec its;
  its.it_value.tv_sec = 0;
  its.it_value.tv_nsec = RETRY_TOKEN_EVERY_NS;
  its.it_interval.tv_sec = 0;
  its.it_interval.tv_nsec = RETRY_TOKEN_EVERY_NS;
  res = timerfd_settime(timer_fd, 0, &its, NULL);
  if (res == -1) {
    perror("timerfd_settime");
    exit(1);
  }
}

int main(int argc, char **argv) {
  setbuf(stdout, NULL);
  setbuf(stderr, NULL);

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

  init_timer();

  epollfd = epoll_create1(0);
  if (epollfd == -1) {
    perror("epoll_create1");
    exit(EXIT_FAILURE);
  }

  ev.events = EPOLLIN;
  ev.data.fd = udp_sock;
  res = epoll_ctl(epollfd, EPOLL_CTL_ADD, udp_sock, &ev);
  if (res == -1) {
    perror("epoll_ctl(udp_sock)");
    exit(1);
  }

  while (1) {
    int nfds = epoll_wait(epollfd, events, MAX_EPOLL_EVENTS, -1);
    if (nfds == -1) {
      perror("epoll_wait");
      exit(1);
    }
    for (int n = 0; n < nfds; ++n) {
      if (events[n].data.fd == udp_sock) {
        on_msg_received();
      } else if (events[n].data.fd == timer_fd) {
        uint64_t exp;
        read(timer_fd, &exp, sizeof(uint64_t));

        time_t current_time = time(NULL);
        double age = difftime(current_time, last_sent_token);
        if (!ack_received && age > RETRY_TOKEN_EVERY_NS) {
          send_token(private_token);
          last_sent_token = time(NULL);
        }
      }
    }
  }

  close(udp_sock);
  close(next_hop_sock);
}