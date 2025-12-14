/* crieur.c
 * Nom : DIAKHATE , EL HADJI MOUSSA
 * Code permanent : DIAE86270200
 *
 */

#define _POSIX_C_SOURCE 200809L

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <signal.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <sys/poll.h>
#include <ctype.h>
#include <errno.h>
#include <time.h>

#define BUFFER_SIZE 5000
#define MAX_CLIENTS 10
#define MAX_PENDING 10
#define MAX_DATA_SIZE (BUFFER_SIZE - sizeof(int) - sizeof(size_t) - sizeof(int))

typedef struct {
    int client_id;
    size_t data_len;
    int is_complete;
    char data[MAX_DATA_SIZE];
} pipe_message_t;

typedef struct {
    int fd;
    int active;
    int client_id;
    int complete_received;
} client_data_t;

typedef struct {
    int client_id;
    char *buffer;
    size_t buffer_len;
    size_t buffer_capacity;
} response_buffer_t;

typedef struct {
    int master_to_a[2];
    int a_to_b[2];
    int b_to_c[2];
    int c_to_master[2];
} pipes_t;

volatile sig_atomic_t stop_server = 0;
volatile sig_atomic_t child_died = 0;
static int next_client_id = 1;
static pipes_t pipes;
static int server_socket = -1;

static void handle_signal(int sig) {
    if (sig == SIGTERM || sig == SIGINT) {
        stop_server = 1;
    } else if (sig == SIGCHLD) {
        child_died = 1;
    }
}

static void setup_signal_handler(void) {
    struct sigaction sa;
    sa.sa_handler = handle_signal;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = SA_RESTART;
    sigaction(SIGTERM, &sa, NULL);
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGCHLD, &sa, NULL);
    signal(SIGPIPE, SIG_IGN);
}

/* Processus A : Majuscule */
static void processus_a(void) {
    close(pipes.master_to_a[1]);
    close(pipes.a_to_b[0]);
    close(pipes.b_to_c[0]);
    close(pipes.b_to_c[1]);
    close(pipes.c_to_master[0]);
    close(pipes.c_to_master[1]);

    pipe_message_t msg;
    while (read(pipes.master_to_a[0], &msg, sizeof(msg)) == sizeof(msg)) {
        for (size_t i = 0; i < msg.data_len; i++) {
            msg.data[i] = toupper((unsigned char)msg.data[i]);
        }
        if (write(pipes.a_to_b[1], &msg, sizeof(msg)) != sizeof(msg)) {
            break;
        }
    }
    close(pipes.master_to_a[0]);
    close(pipes.a_to_b[1]);
    _exit(0);
}


typedef struct {
    int client_id;
    time_t start_time;
    pipe_message_t *messages;
    int num_messages;
    int capacity;
} client_timing_t;

static void processus_b(void) {
    close(pipes.master_to_a[0]);
    close(pipes.master_to_a[1]);
    close(pipes.a_to_b[1]);
    close(pipes.b_to_c[0]);
    close(pipes.c_to_master[0]);
    close(pipes.c_to_master[1]);

    client_timing_t timings[MAX_CLIENTS];
    int num_timings = 0;
    memset(timings, 0, sizeof(timings));

    while (1) {
        /* Lire le premier message (bloquant si rien en attente) */
        pipe_message_t msg;
        ssize_t n = read(pipes.a_to_b[0], &msg, sizeof(msg));
        if (n <= 0) break;
        if (n != sizeof(msg)) continue;

        /* Créer une entrée pour ce client */
        if (num_timings >= MAX_CLIENTS) continue;
        int idx = num_timings++;
        timings[idx].client_id = msg.client_id;
        timings[idx].start_time = time(NULL);
        timings[idx].capacity = 10;
        timings[idx].messages = malloc(timings[idx].capacity * sizeof(pipe_message_t));
        timings[idx].num_messages = 0;
        if (!timings[idx].messages) {
            num_timings--;
            continue;
        }
        timings[idx].messages[timings[idx].num_messages++] = msg;

        /* Attendre 50ms pour voir si d'autres clients arrivent (simultanés) */
        struct pollfd pfd;
        pfd.fd = pipes.a_to_b[0];
        pfd.events = POLLIN;

        time_t batch_start = time(NULL);
        while (1) {
            int poll_ret = poll(&pfd, 1, 50);

            /* Timeout ou erreur → sortir */
            if (poll_ret <= 0) break;

            /* Rien à lire → sortir */
            if (!(pfd.revents & POLLIN)) break;

            pipe_message_t new_msg;
            n = read(pipes.a_to_b[0], &new_msg, sizeof(new_msg));
            if (n <= 0) break;
            if (n != sizeof(new_msg)) continue;

            /* Chercher si ce client existe déjà */
            int found = -1;
            for (int i = 0; i < num_timings; i++) {
                if (timings[i].client_id == new_msg.client_id) {
                    found = i;
                    break;
                }
            }

            if (found == -1) {
                /* Nouveau client simultané */
                if (num_timings >= MAX_CLIENTS) continue;
                found = num_timings++;
                timings[found].client_id = new_msg.client_id;
                timings[found].start_time = batch_start;  /* Même heure de départ */
                timings[found].capacity = 10;
                timings[found].messages = malloc(timings[found].capacity * sizeof(pipe_message_t));
                timings[found].num_messages = 0;
                if (!timings[found].messages) {
                    num_timings--;
                    continue;
                }
            }

            /* Ajouter le message au buffer du client */
            if (timings[found].num_messages >= timings[found].capacity) {
                timings[found].capacity *= 2;
                pipe_message_t *new_buf = realloc(timings[found].messages,
                                                  timings[found].capacity * sizeof(pipe_message_t));
                if (new_buf) {
                    timings[found].messages = new_buf;
                } else {
                    continue;
                }
            }
            timings[found].messages[timings[found].num_messages++] = new_msg;

            /* Si on attend depuis trop longtemps, arrêter la collecte */
            if (time(NULL) - batch_start >= 1) break;
        }

        /* Maintenant attendre jusqu'à 1 seconde depuis batch_start */
        time_t elapsed = time(NULL) - batch_start;
        if (elapsed < 1) {
            sleep(1 - elapsed);
        }

        /* Envoyer tous les clients de ce batch */
        for (int i = 0; i < num_timings; i++) {
            for (int j = 0; j < timings[i].num_messages; j++) {
                if (write(pipes.b_to_c[1], &timings[i].messages[j],
                         sizeof(pipe_message_t)) != sizeof(pipe_message_t)) {
                    goto cleanup;
                }
            }
            free(timings[i].messages);
            timings[i].messages = NULL;
        }

        /* Réinitialiser pour le prochain batch */
        num_timings = 0;
    }

cleanup:
    for (int i = 0; i < num_timings; i++) {
        if (timings[i].messages) free(timings[i].messages);
    }
    close(pipes.a_to_b[0]);
    close(pipes.b_to_c[1]);
    _exit(0);
}

/* Processus C : Remplace '.' par '!!!' */
typedef struct {
    int client_id;
    char *buffer;
    size_t buffer_len;
    size_t buffer_capacity;
} client_buffer_t;

static void processus_c(void) {
    close(pipes.master_to_a[0]);
    close(pipes.master_to_a[1]);
    close(pipes.a_to_b[0]);
    close(pipes.a_to_b[1]);
    close(pipes.b_to_c[1]);
    close(pipes.c_to_master[0]);

    client_buffer_t buffers[MAX_CLIENTS];
    int num_buffers = 0;
    memset(buffers, 0, sizeof(buffers));

    pipe_message_t msg;
    while (read(pipes.b_to_c[0], &msg, sizeof(msg)) == sizeof(msg)) {
        int idx = -1;
        for (int i = 0; i < num_buffers; i++) {
            if (buffers[i].client_id == msg.client_id) {
                idx = i;
                break;
            }
        }

        if (idx == -1 && num_buffers < MAX_CLIENTS) {
            idx = num_buffers++;
            buffers[idx].client_id = msg.client_id;
            buffers[idx].buffer_capacity = 200 * 1024;
            buffers[idx].buffer = malloc(buffers[idx].buffer_capacity);
            buffers[idx].buffer_len = 0;
            if (!buffers[idx].buffer) {
                num_buffers--;
                continue;
            }
        }

        if (idx == -1) continue;

        for (size_t i = 0; i < msg.data_len; i++) {
            if (msg.data[i] == '.') {
                size_t needed = buffers[idx].buffer_len + 3;
                if (needed > buffers[idx].buffer_capacity) {
                    size_t new_cap = buffers[idx].buffer_capacity * 2;
                    while (new_cap < needed) new_cap *= 2;
                    char *new_buf = realloc(buffers[idx].buffer, new_cap);
                    if (new_buf) {
                        buffers[idx].buffer = new_buf;
                        buffers[idx].buffer_capacity = new_cap;
                    } else {
                        break;
                    }
                }
                buffers[idx].buffer[buffers[idx].buffer_len++] = '!';
                buffers[idx].buffer[buffers[idx].buffer_len++] = '!';
                buffers[idx].buffer[buffers[idx].buffer_len++] = '!';
                break;
            } else {
                if (buffers[idx].buffer_len + 1 > buffers[idx].buffer_capacity) {
                    size_t new_cap = buffers[idx].buffer_capacity * 2;
                    char *new_buf = realloc(buffers[idx].buffer, new_cap);
                    if (new_buf) {
                        buffers[idx].buffer = new_buf;
                        buffers[idx].buffer_capacity = new_cap;
                    } else {
                        break;
                    }
                }
                buffers[idx].buffer[buffers[idx].buffer_len++] = msg.data[i];
            }
        }

        if (msg.is_complete) {
            size_t remaining = buffers[idx].buffer_len;
            size_t offset = 0;

            while (remaining > 0) {
                size_t chunk = remaining > MAX_DATA_SIZE ? MAX_DATA_SIZE : remaining;
                pipe_message_t out;
                out.client_id = msg.client_id;
                out.data_len = chunk;
                out.is_complete = (remaining == chunk) ? 1 : 0;
                memcpy(out.data, buffers[idx].buffer + offset, chunk);

                if (write(pipes.c_to_master[1], &out, sizeof(out)) != sizeof(out)) {
                    break;
                }

                offset += chunk;
                remaining -= chunk;
            }

            free(buffers[idx].buffer);
            for (int i = idx; i < num_buffers - 1; i++) {
                buffers[i] = buffers[i + 1];
            }
            num_buffers--;
        }
    }

    for (int i = 0; i < num_buffers; i++) {
        if (buffers[i].buffer) free(buffers[i].buffer);
    }

    close(pipes.b_to_c[0]);
    close(pipes.c_to_master[1]);
    _exit(0);
}

/* Création des processus enfants */
static int create_children(pid_t p[3]) {
    if (pipe(pipes.master_to_a) || pipe(pipes.a_to_b) ||
        pipe(pipes.b_to_c) || pipe(pipes.c_to_master)) {
        return -1;
    }

    p[0] = fork();
    if (p[0] < 0) return -1;
    if (p[0] == 0) processus_a();

    p[1] = fork();
    if (p[1] < 0) return -1;
    if (p[1] == 0) processus_b();

    p[2] = fork();
    if (p[2] < 0) return -1;
    if (p[2] == 0) processus_c();

    close(pipes.master_to_a[0]);
    close(pipes.a_to_b[0]);
    close(pipes.a_to_b[1]);
    close(pipes.b_to_c[0]);
    close(pipes.b_to_c[1]);
    close(pipes.c_to_master[1]);

    return 0;
}

/* Création socket UNIX */
static int create_socket(const char *path) {
    int fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0) return -1;

    struct sockaddr_un addr;
    memset(&addr, 0, sizeof(addr));
    addr.sun_family = AF_UNIX;
    strncpy(addr.sun_path, path, sizeof(addr.sun_path) - 1);

    unlink(path);

    if (bind(fd, (struct sockaddr*)&addr, sizeof(addr)) < 0) {
        close(fd);
        return -1;
    }

    if (listen(fd, MAX_PENDING) < 0) {
        close(fd);
        return -1;
    }

    return fd;
}

/* Gestion des buffers de réponse */
static response_buffer_t* find_or_create_response_buffer(response_buffer_t *buffers,
                                                          int *num_buffers,
                                                          int client_id) {
    for (int i = 0; i < *num_buffers; i++) {
        if (buffers[i].client_id == client_id) {
            return &buffers[i];
        }
    }

    if (*num_buffers >= MAX_CLIENTS) return NULL;

    response_buffer_t *buf = &buffers[(*num_buffers)++];
    buf->client_id = client_id;
    buf->buffer_capacity = 200 * 1024;
    buf->buffer = malloc(buf->buffer_capacity);
    buf->buffer_len = 0;

    if (!buf->buffer) {
        (*num_buffers)--;
        return NULL;
    }

    return buf;
}

/* Serveur principal */
static void run_server(const char *path) {
    pid_t child_pids[3];
    client_data_t clients[MAX_CLIENTS];
    response_buffer_t response_buffers[MAX_CLIENTS];
    int num_response_buffers = 0;

    server_socket = create_socket(path);
    if (server_socket < 0) {
        perror("socket");
        exit(1);
    }

    if (create_children(child_pids) < 0) {
        perror("children");
        close(server_socket);
        unlink(path);
        exit(1);
    }

    for (int i = 0; i < MAX_CLIENTS; i++) {
        clients[i].fd = -1;
        clients[i].active = 0;
        clients[i].client_id = 0;
        clients[i].complete_received = 0;
    }

    memset(response_buffers, 0, sizeof(response_buffers));

    while (!stop_server) {
        if (child_died) {
            child_died = 0;
            int status;
            pid_t pid = waitpid(-1, &status, WNOHANG);
            if (pid > 0 && !stop_server) {
                fprintf(stderr, "Child process %d died unexpectedly\n", pid);
                stop_server = 1;
            }
        }

        struct pollfd fds[MAX_CLIENTS + 2];
        int nfds = 0;

        fds[nfds].fd = server_socket;
        fds[nfds].events = POLLIN;
        nfds++;

        fds[nfds].fd = pipes.c_to_master[0];
        fds[nfds].events = POLLIN;
        nfds++;

        for (int i = 0; i < MAX_CLIENTS; i++) {
            if (clients[i].active && clients[i].fd >= 0) {
                fds[nfds].fd = clients[i].fd;
                fds[nfds].events = POLLIN;
                nfds++;
            }
        }

        int poll_result = poll(fds, nfds, 1000);
        if (poll_result < 0) {
            if (errno == EINTR) continue;
            break;
        }
        if (poll_result == 0) continue;

        if (fds[0].revents & POLLIN) {
            int client_fd = accept(server_socket, NULL, NULL);
            if (client_fd >= 0) {
                int idx = -1;
                for (int i = 0; i < MAX_CLIENTS; i++) {
                    if (clients[i].fd == -1) {
                        idx = i;
                        break;
                    }
                }

                if (idx >= 0) {
                    clients[idx].fd = client_fd;
                    clients[idx].active = 1;
                    clients[idx].client_id = next_client_id++;
                    clients[idx].complete_received = 0;
                } else {
                    close(client_fd);
                }
            }
        }

        if (fds[1].revents & POLLIN) {
            pipe_message_t response;
            ssize_t n = read(pipes.c_to_master[0], &response, sizeof(response));
            if (n == sizeof(response)) {
                response_buffer_t *rbuf = find_or_create_response_buffer(
                    response_buffers, &num_response_buffers, response.client_id);

                if (rbuf) {
                    size_t needed = rbuf->buffer_len + response.data_len;
                    if (needed > rbuf->buffer_capacity) {
                        size_t new_cap = rbuf->buffer_capacity;
                        while (new_cap < needed) {
                            new_cap *= 2;
                        }
                        char *new_buf = realloc(rbuf->buffer, new_cap);
                        if (new_buf) {
                            rbuf->buffer = new_buf;
                            rbuf->buffer_capacity = new_cap;
                        } else {
                            continue;
                        }
                    }

                    memcpy(rbuf->buffer + rbuf->buffer_len, response.data, response.data_len);
                    rbuf->buffer_len += response.data_len;

                    if (response.is_complete) {
                        for (int i = 0; i < MAX_CLIENTS; i++) {
                            if (clients[i].active && clients[i].client_id == response.client_id) {
                                ssize_t written = 0;
                                ssize_t total = rbuf->buffer_len;
                                while (written < total) {
                                    ssize_t w = write(clients[i].fd, rbuf->buffer + written, total - written);
                                    if (w <= 0) break;
                                    written += w;
                                }
                                shutdown(clients[i].fd, SHUT_WR);
                                close(clients[i].fd);
                                clients[i].fd = -1;
                                clients[i].active = 0;
                                break;
                            }
                        }

                        free(rbuf->buffer);
                        for (int i = (rbuf - response_buffers); i < num_response_buffers - 1; i++) {
                            response_buffers[i] = response_buffers[i + 1];
                        }
                        num_response_buffers--;
                    }
                }
            }
        }

        for (int i = 2; i < nfds; i++) {
            if (fds[i].revents & POLLIN) {
                int client_idx = -1;
                for (int j = 0; j < MAX_CLIENTS; j++) {
                    if (clients[j].fd == fds[i].fd) {
                        client_idx = j;
                        break;
                    }
                }

                if (client_idx >= 0 && clients[client_idx].active &&
                    !clients[client_idx].complete_received) {
                    char buffer[BUFFER_SIZE];
                    ssize_t n = read(clients[client_idx].fd, buffer, BUFFER_SIZE);

                    if (n > 0) {
                        size_t pos = 0;
                        int has_period = 0;

                        for (ssize_t k = 0; k < n; k++) {
                            if (buffer[k] == '.') {
                                has_period = 1;
                                clients[client_idx].complete_received = 1;
                                break;
                            }
                        }

                        while (pos < (size_t)n) {
                            pipe_message_t msg;
                            msg.client_id = clients[client_idx].client_id;

                            size_t remaining = n - pos;
                            size_t chunk_size = remaining > MAX_DATA_SIZE ? MAX_DATA_SIZE : remaining;

                            int period_in_chunk = 0;
                            if (has_period) {
                                for (size_t k = 0; k < chunk_size; k++) {
                                    if (buffer[pos + k] == '.') {
                                        chunk_size = k + 1;
                                        period_in_chunk = 1;
                                        break;
                                    }
                                }
                            }

                            msg.data_len = chunk_size;
                            msg.is_complete = period_in_chunk;
                            memcpy(msg.data, buffer + pos, chunk_size);

                            write(pipes.master_to_a[1], &msg, sizeof(msg));

                            if (period_in_chunk) break;
                            pos += chunk_size;
                        }
                    } else {
                        close(clients[client_idx].fd);
                        clients[client_idx].fd = -1;
                        clients[client_idx].active = 0;
                    }
                }
            }
        }
    }

    close(server_socket);
    unlink(path);
    close(pipes.master_to_a[1]);
    close(pipes.c_to_master[0]);

    for (int i = 0; i < 3; i++) {
        kill(child_pids[i], SIGTERM);
        waitpid(child_pids[i], NULL, 0);
    }

    for (int i = 0; i < MAX_CLIENTS; i++) {
        if (clients[i].fd != -1) {
            close(clients[i].fd);
        }
    }

    for (int i = 0; i < num_response_buffers; i++) {
        if (response_buffers[i].buffer) {
            free(response_buffers[i].buffer);
        }
    }
}

int main(int argc, char *argv[]) {
    if (argc != 2) {
        fprintf(stderr, "Usage: %s CHEMIN_SOCKET_UNIX\n", argv[0]);
        return 1;
    }

    setup_signal_handler();
    run_server(argv[1]);

    return 0;
}