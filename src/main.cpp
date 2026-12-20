#include <arpa/inet.h>
#include <cerrno>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <error.h>
#include <fcntl.h>
#include <inttypes.h>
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
auto last_sent_token = std::chrono::steady_clock::now();
int udp_sock;
int timer_fd;
int res;
struct sockaddr_in next_hop;
int rate_limiter_fd;
const char *next_hostname;
const char *next_port;

constexpr auto RETRY_TOKEN_PERIOD = std::chrono::milliseconds(200);
const int RETRY_TOKEN_EVERY_NS = 200000000;
const int MAX_EPOLL_EVENTS = 100;

uint64_t EGRESS_TOKENS_PER_S = 2;
uint64_t egress_tokens_count = 2;

int epollfd;
struct epoll_event ev, events[MAX_EPOLL_EVENTS];

struct message {
  u_int8_t type; // 'T' or 'A'
  message_num number;
};
constexpr size_t message_len = sizeof(message);

bool ack_received = false;
u_int64_t private_token = 0;

uint16_t read_port(char *txt) {
  char *ptr;
  auto port = strtol(txt, &ptr, 10);
  if (*ptr != 0 || port < 1 || (port > ((1 << 16) - 1)))
    error(1, 0, "illegal argument %s", txt);
  return port;
}

void print_ipv4(const sockaddr_in &ca, const message &msg) {
  char ip_str[INET_ADDRSTRLEN];
  inet_ntop(AF_INET, &ca.sin_addr, ip_str, INET_ADDRSTRLEN);
  printf("[INFO] received %c %" PRIu64 " from %s:%" PRIu16 "\n", msg.type,
         msg.number, ip_str, ntohs(ca.sin_port));
}
void print_ack_received() { printf("[INFO] ACK received\n"); }
void print_token_received() { printf("[INFO] Token received\n"); }
void print_sending_ack(message_num ack) {
  printf("[INFO] Sending ACK=%" PRIu64 "\n", ack);
}
void print_sending_token(message_num token) {
  printf("[INFO] Sending Token=%" PRIu64 "\n", token);
}

int easy_addrinfo(const char *host, const char *port,
                  sockaddr_in &destination) {
  addrinfo hints{};
  hints.ai_family = AF_INET;
  hints.ai_socktype = SOCK_DGRAM;
  hints.ai_protocol = IPPROTO_UDP;

  addrinfo *result = nullptr;

  int s = getaddrinfo(host, port, &hints, &result);

  if (s != 0) {
    fprintf(stderr, "[WARN] getaddrinfo(%s): %s\n", host, gai_strerror(s));
    return false;
  }

  int found = 0;

  for (addrinfo *rp = result; rp != nullptr; rp = rp->ai_next) {
    if (rp->ai_family == AF_INET && rp->ai_addrlen >= sizeof(sockaddr_in)) {

      memcpy(&destination, rp->ai_addr, sizeof(sockaddr_in));
      found = 1;
      break;
    }
  }

  freeaddrinfo(result);

  return found;
}

void send_ack(message_num ack) {
  message msg{'A', ack};
  if (next_hop.sin_addr.s_addr == 0) {
    if (!easy_addrinfo(next_hostname, next_port, next_hop)) {
      return;
    }
  }
  sendto(udp_sock, &msg, message_len, 0,
         reinterpret_cast<sockaddr *>(&next_hop), sizeof(next_hop));
  print_sending_ack(ack);
}

void enqueue_timer() {
  ev.events = EPOLLIN;
  ev.data.fd = timer_fd;
  res = epoll_ctl(epollfd, EPOLL_CTL_ADD, timer_fd, &ev);
  if (res == -1) {
    if (errno == EEXIST) {
      return;
    }
    perror("epoll_ctl(timer_fd,add)");
    exit(1);
  }
}

void dequeue_timer() {
  res = epoll_ctl(epollfd, EPOLL_CTL_DEL, timer_fd, NULL);
  if (res == -1) {
    if (errno == ENOENT) {
      return;
    }
    perror("epoll_ctl(timer_fd,del)");
    exit(1);
  }
}

void on_ack_received(message_num ack) {
  if (ack == private_token) {
    ack_received = true;
    print_ack_received();
  } else if (ack > private_token) {
    ack_received = true;
    print_ack_received();
    send_ack(ack);
  }
}

void critical_section() {};

void send_token(message_num token) {
  if (egress_tokens_count == 0) {
    return;
  }
  if (next_hop.sin_addr.s_addr == 0) {
    if (!easy_addrinfo(next_hostname, next_port, next_hop)) {
      return;
    }
  }
  egress_tokens_count--;
  message msg{'T', token};
  sendto(udp_sock, &msg, message_len, 0,
         reinterpret_cast<sockaddr *>(&next_hop), sizeof(next_hop));
  last_sent_token = std::chrono::steady_clock::now();
  print_sending_token(token);
}

void sending_token() {
  ack_received = false;
  send_token(private_token);
  enqueue_timer();
}

void on_token_received(message_num token) {
  if (token <= private_token) {
    return;
  }

  if (!ack_received) {
    ack_received = true;
    dequeue_timer();
  }

  print_token_received();
  send_ack(token);

  critical_section();

  private_token = token + 1;
  sending_token();
}

void on_msg_received() {
  message msg;
  struct sockaddr_in ca;
  socklen_t sl = sizeof(ca);
  int n = recvfrom(udp_sock, &msg, message_len, 0, (sockaddr *)&ca, &sl);

  if (n != message_len)
    return; // invalid messages are ignored

  print_ipv4(ca, msg);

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
  printf("[INFO] Running as init\n");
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
  timer_fd = timerfd_create(CLOCK_MONOTONIC, TFD_NONBLOCK | TFD_CLOEXEC);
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

void init_rate_limiter() {
  rate_limiter_fd = timerfd_create(CLOCK_MONOTONIC, TFD_NONBLOCK | TFD_CLOEXEC);
  if (rate_limiter_fd == -1) {
    perror("timerfd_create");
    exit(1);
  }
  struct itimerspec its;
  its.it_value.tv_sec = 1;
  its.it_value.tv_nsec = 0;
  its.it_interval.tv_sec = 1;
  its.it_interval.tv_nsec = 0;
  res = timerfd_settime(rate_limiter_fd, 0, &its, NULL);
  if (res == -1) {
    perror("timerfd_settime");
    exit(1);
  }
}

int main(int argc, char **argv) {
  setbuf(stdout, NULL);
  setbuf(stderr, NULL);
  memset(&next_hop, 0, sizeof(next_hop));

  if (argc < 4 || argc > 5)
    error(1, 0,
          "Usage: %s <listen_port> <next_host_name_or_ipv4> <next_host_port> "
          "[--init]",
          argv[0]);
  // any non-empty falue for the last arg is treated as --init
  next_hostname = argv[2];
  next_port = argv[3];
  const bool is_init = (argc == 5);

  printf("[INFO] Starting service...\n");
  udp_sock = setup_listen_sock(read_port(argv[1]));

  easy_addrinfo(next_hostname, next_port, next_hop);
  init_timer();
  init_rate_limiter();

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

  ev.events = EPOLLIN;
  ev.data.fd = rate_limiter_fd;
  res = epoll_ctl(epollfd, EPOLL_CTL_ADD, rate_limiter_fd, &ev);
  if (res == -1) {
    perror("epoll_ctl(rate_limiter_fd,add)");
    exit(1);
  }

  if (is_init)
    init();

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
        uint64_t _exp;
        read(timer_fd, &_exp, sizeof(uint64_t));

        auto current = std::chrono::steady_clock::now();
        if (!ack_received && (current - last_sent_token) > RETRY_TOKEN_PERIOD) {
          send_token(private_token);
        }
      } else if (events[n].data.fd == rate_limiter_fd) {
        uint64_t expirations;

        ssize_t s = read(rate_limiter_fd, &expirations, sizeof(expirations));

        if (s == sizeof(expirations)) {
          egress_tokens_count = EGRESS_TOKENS_PER_S;
        } else if (s < 0 && errno != EAGAIN) {
          perror("read(timerfd)");
        }
      }
    }
  }

  close(udp_sock);
}