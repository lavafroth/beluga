#include <pthread.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#include <mpv/client.h>
#include <netdb.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>

#define SECRET_LEN 7
#define HOST_PORT_NULLTERM_LEN 263

const uint64_t PAUSE_ID = 0x4553554150;
const uint64_t SEEK_ID = 0x4b454553;
const uint64_t NETWORK_ID = 0x4b524f5754454e;

typedef struct {
  mpv_handle *handle;
  int *socket_fd;
} WorkerTask;

typedef struct {
  char secret[SECRET_LEN];
  char type;
  union {
    int pause;
    double playhead;
  } u;
} Message;

// void worker(WorkerTask arg)
void *worker_fn(void *arg) {
  WorkerTask task = *(WorkerTask *)arg;
  Message message;

  while (1) {
    if (read(*(task.socket_fd), &message, sizeof(Message)) == -1)
      continue;

    if (message.type == 'P') {
      printf("peer: pause = %d\n\n", message.u.pause);
      mpv_set_property_async(task.handle, NETWORK_ID, "pause", MPV_FORMAT_FLAG,
                             &message.u.pause);
    }

    if (message.type == 'S') {
      printf("peer: playhead = %f\n\n", message.u.playhead);
      mpv_set_property_async(task.handle, NETWORK_ID, "time-pos",
                             MPV_FORMAT_DOUBLE, &message.u.playhead);
    }
  }
}

char *script_opts_get(mpv_node *script_opts, char *opt_name) {
  mpv_node_list *list = script_opts->u.list;
  for (int i = 0; i < list->num; i++) {
    if (strcmp(list->keys[i], opt_name) == 0) {
      return list->values[i].u.string;
    }
  }
  return 0;
}

int mpv_open_cplugin(mpv_handle *handle) {
  char host_port_arena[HOST_PORT_NULLTERM_LEN];

  mpv_node script_opts;
  if (mpv_get_property(handle, "script-opts", MPV_FORMAT_NODE, &script_opts) <
      0) {
    return -1;
  }

  char *host_port = script_opts_get(&script_opts, "beluga-server");
  if (!host_port) {
    mpv_free_node_contents(&script_opts);
    return -1;
  }

  size_t i = 0;
  char *host = host_port_arena;
  char *port = 0;

  for (; i < HOST_PORT_NULLTERM_LEN - 1; i++) {
    if (!host_port[i])
      break;
    if (!port && host_port[i] == ':') {
      host_port_arena[i] = 0;
      port = host_port_arena + i + 1;
      continue;
    }
    host_port_arena[i] = host_port[i];
  }

  host_port_arena[i] = 0;

  char *secret = script_opts_get(&script_opts, "beluga-secret");
  if (!secret) {
    mpv_free_node_contents(&script_opts);
    return -1;
  }

  Message message;
  strncpy(message.secret, secret, SECRET_LEN);

  mpv_free_node_contents(&script_opts);

  struct addrinfo hints, *result, *rp;
  int socket_fd;

  // taken from getaddrinfo man page example
  memset(&hints, 0, sizeof(struct addrinfo));
  hints.ai_family = AF_UNSPEC;     /* Allow IPv4 or IPv6 */
  hints.ai_socktype = SOCK_STREAM; /* Datagram socket */

  printf("connecting to %s at port %s\n\n", host, port);

  int getaddrinfo_result = getaddrinfo(host, port, &hints, &result);
  if (getaddrinfo_result != 0) {
    fprintf(stderr, "getaddrinfo: %s\n", gai_strerror(getaddrinfo_result));
    return -1;
  }

  for (rp = result; rp; rp = rp->ai_next) {
    socket_fd = socket(rp->ai_family, rp->ai_socktype, rp->ai_protocol);
    if (socket_fd == -1)
      continue;

    if (connect(socket_fd, rp->ai_addr, rp->ai_addrlen) != -1)
      break;

    close(socket_fd);
  }

  if (!rp) {
    fprintf(stderr, "Could not connect to host %s at port %s\n", host, port);
    return -1;
  }

  freeaddrinfo(result);
  WorkerTask task = {
      .handle = handle,
      .socket_fd = &socket_fd,
  };

  pthread_t worker;
  pthread_create(&worker, NULL, worker_fn, &task);
  mpv_observe_property(handle, PAUSE_ID, "pause", MPV_FORMAT_FLAG);
  int skip_next = 0;
  while (1) {
    mpv_event *event = mpv_wait_event(handle, -1);
    if (event->event_id == MPV_EVENT_SHUTDOWN)
      break;

    if (event->reply_userdata == NETWORK_ID) {
      skip_next = 1;
      continue;
    }

    if (skip_next) {
      skip_next = 0;
      continue;
    }

    if (event->reply_userdata == SEEK_ID) {
      message.type = 'S';
      message.u.playhead =
          *(double *)(((mpv_event_property *)event->data)->data);
      if (write(socket_fd, (void *)&message, sizeof(Message)) < 0) {
        fprintf(stderr, "failed to send playhead timestamp %f to peer\n",
                message.u.playhead);
      }
      continue;
    }

    if (event->reply_userdata == PAUSE_ID) {
      message.type = 'P';
      message.u.pause = *(int *)(((mpv_event_property *)event->data)->data);
      if (write(socket_fd, (void *)&message, sizeof(Message)) < 0) {
        fprintf(stderr, "failed to send %s event to peer\n",
                message.u.pause ? "pause" : "play");
      }
      continue;
    }

    if (event->event_id == MPV_EVENT_SEEK)
      mpv_get_property_async(handle, SEEK_ID, "time-pos", MPV_FORMAT_DOUBLE);
  }

  pthread_cancel(worker);
  pthread_join(worker, NULL);
  close(socket_fd);
  return 0;
}
