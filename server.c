#include <netdb.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>

const size_t SECRET_LEN = 7;
const size_t BUF_SIZE = 16;
const int MAX_USERS = 64;

pthread_mutex_t mut = PTHREAD_MUTEX_INITIALIZER;

void *bufptr = NULL;
int parking_lot[64];
char *secret;

void *worker(void *arg);

int main(int argc, char *argv[]) {
  int sfd, s;
  socklen_t peer_addrlen;
  struct addrinfo hints;
  struct addrinfo *result, *rp;
  struct sockaddr_storage peer_addr;

  if (argc != 3) {
    fprintf(stderr, "Usage: %s port joining-code\n", argv[0]);
    exit(EXIT_FAILURE);
  }

  secret = argv[2];

  memset(&hints, 0, sizeof(hints));
  hints.ai_family = AF_UNSPEC;     /* Allow IPv4 or IPv6 */
  hints.ai_socktype = SOCK_STREAM; /* Datagram socket */
  hints.ai_flags = AI_PASSIVE;     /* For wildcard IP address */

  s = getaddrinfo(NULL, argv[1], &hints, &result);
  if (s != 0) {
    fprintf(stderr, "getaddrinfo: %s\n", gai_strerror(s));
    exit(EXIT_FAILURE);
  }

  for (rp = result; rp != NULL; rp = rp->ai_next) {
    sfd = socket(rp->ai_family, rp->ai_socktype, rp->ai_protocol);
    if (sfd == -1)
      continue;

    if (bind(sfd, rp->ai_addr, rp->ai_addrlen) == 0)
      break; /* Success */

    close(sfd);
  }

  freeaddrinfo(result); /* No longer needed */

  if (rp == NULL) { /* No address succeeded */
    fprintf(stderr, "Could not bind\n");
    exit(EXIT_FAILURE);
  }

  listen(sfd, MAX_USERS);

  for (int i = 0; i < MAX_USERS; i++) {
    parking_lot[i] = -1;
  }

  for (;;) {
    peer_addrlen = sizeof(peer_addr);
    int client_socket =
        accept(sfd, (struct sockaddr *)&peer_addr, &peer_addrlen);

    if (client_socket < 0)
      continue; // accept failed

    int accepted = 0, i = 0;
    for (; i < MAX_USERS; i++) {
      accepted = parking_lot[i] == -1;
      if (accepted) {
        parking_lot[i] = client_socket;
        break;
      }
    }

    if (!accepted)
      continue;

    pthread_t thread;
    pthread_create(&thread, NULL, worker, parking_lot + i);
  }
}

void *worker(void *arg) {
  char buf[BUF_SIZE];
  int fd = *(int *)arg;
  int unable_to_read = 0;
  while (unable_to_read < 8) {
    ssize_t result = read(fd, buf, 16);
    if (result < 0) {
      unable_to_read += 1;
      continue;
    }

    if (strncmp(buf, secret, SECRET_LEN) != 0) {
      unable_to_read += 1;
      continue;
    }
    pthread_mutex_lock(&mut);

    for (int i = 0; i < MAX_USERS; i++) {
      int peer = parking_lot[i];
      if (peer == -1 || peer == fd)
        continue;

      if (write(peer, buf, 16) < 0) {
        fprintf(stderr, "unable to write message to peer at socket %d\n", peer);
        continue;
      }
    }

    pthread_mutex_unlock(&mut);
  }


  fprintf(stderr, "dropping connection at socket: %d", fd);

  // client has gone; empty the parking lot
  pthread_mutex_lock(&mut);
  *(int *)arg = -1;
  pthread_mutex_unlock(&mut);

  close(fd);
  return 0;
}
