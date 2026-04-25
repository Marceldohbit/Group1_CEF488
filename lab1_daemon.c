#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <syslog.h>
#include <errno.h>
#include <string.h>
#include <time.h>
#include <signal.h>
#include <sys/wait.h>
#include <sys/resource.h>
#include <sys/file.h>

// =============================
// TASK 2: GLOBAL RUNNING FLAG
// =============================
volatile sig_atomic_t running = 1;

// =============================
// TASK 2: SIGNAL HANDLERS
// =============================
void handle_stop(int sig) {
    running = 0;
}

void handle_sigchld(int sig) {
    while (waitpid(-1, NULL, WNOHANG) > 0);
}

int main() {

    pid_t pid;

    // =============================
    // TASK 1: DAEMONIZATION START
    // =============================
    pid = fork();
    if (pid < 0) exit(EXIT_FAILURE);
    if (pid > 0) exit(EXIT_SUCCESS);

    if (setsid() < 0) exit(EXIT_FAILURE);

    umask(0);
    chdir("/");

    for (int i = sysconf(_SC_OPEN_MAX); i >= 0; i--) {
        close(i);
    }

    int fd = open("/dev/null", O_RDWR);
    dup2(fd, STDIN_FILENO);
    dup2(fd, STDOUT_FILENO);
    dup2(fd, STDERR_FILENO);
    // =============================
    // TASK 1: DAEMONIZATION END
    // =============================


    // =============================
    // TASK 1: LOGGING START
    // =============================
    openlog("mydaemon", LOG_PID | LOG_CONS, LOG_DAEMON);
    // =============================
    // TASK 1: LOGGING END
    // =============================


    // =============================
    // TASK 3: PID FILE + LOCKING
    // =============================
    int pid_fd = open("/tmp/mydaemon.pid", O_RDWR | O_CREAT, 0640);
    if (pid_fd < 0) {
        syslog(LOG_ERR, "Cannot open PID file");
        exit(EXIT_FAILURE);
    }

    if (flock(pid_fd, LOCK_EX | LOCK_NB) < 0) {
        syslog(LOG_ERR, "Daemon already running");
        exit(EXIT_FAILURE);
    }

    ftruncate(pid_fd, 0);
    dprintf(pid_fd, "%d\n", getpid());
    // =============================


    // =============================
    // TASK 2: SIGNAL SETUP
    // =============================
    struct sigaction sa;

    sa.sa_handler = handle_stop;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = 0;

    sigaction(SIGTERM, &sa, NULL);
    sigaction(SIGINT, &sa, NULL);

    struct sigaction sa_child;

    sa_child.sa_handler = handle_sigchld;
    sigemptyset(&sa_child.sa_mask);
    sa_child.sa_flags = SA_RESTART;

    sigaction(SIGCHLD, &sa_child, NULL);
    // =============================


    // =============================
    // TASK 1: PIPE CREATION
    // =============================
    int pipe1[2];
    int pipe2[2];

    if (pipe(pipe1) == -1) {
        syslog(LOG_ERR, "Pipe1 creation failed");
        unlink("/tmp/mydaemon.pid");
        exit(EXIT_FAILURE);
    }

    if (pipe(pipe2) == -1) {
        syslog(LOG_ERR, "Pipe2 creation failed");

        close(pipe1[0]);
        close(pipe1[1]);

        unlink("/tmp/mydaemon.pid");
        exit(EXIT_FAILURE);
    }
    // =============================


    // =============================
    // TASK 1: FIRST CHILD (REAL)
    // =============================
    pid = fork();

    if (pid < 0) {
        syslog(LOG_ERR, "Fork failed");
        unlink("/tmp/mydaemon.pid");
        exit(EXIT_FAILURE);
    }

    if (pid == 0) {
        // =============================
        // CHILD PROCESS
        // =============================
        close(pipe1[1]);
        close(pipe2[0]);

        fcntl(pipe1[0], F_SETFL, O_NONBLOCK);

        int sum = 0;
        int value;

        while (1) {
            int n = read(pipe1[0], &value, sizeof(value));

            if (n > 0) {
                sum += value;
                write(pipe2[1], &sum, sizeof(sum));
            }
            else if (n == 0) {
                break;
            }
            else if (errno == EAGAIN) {
                struct timespec ts = {0, 100000000};
                nanosleep(&ts, NULL);
            }
        }

        close(pipe1[0]);
        close(pipe2[1]);
        exit(EXIT_SUCCESS);
    }


    // =============================
    // PARENT CONTINUES HERE
    // =============================
    pid_t child_pid = pid;

    close(pipe1[0]);
    close(pipe2[1]);

    fcntl(pipe1[1], F_SETFL, O_NONBLOCK);
    fcntl(pipe2[0], F_SETFL, O_NONBLOCK);


    // =============================
    // TASK 3: RESOURCE LIMIT (FIXED)
    // Apply AFTER first fork
    // =============================
    struct rlimit rl;
    rl.rlim_cur = 2;   // allow parent + child
    rl.rlim_max = 2;

    if (setrlimit(RLIMIT_NPROC, &rl) != 0) {
        syslog(LOG_ERR, "Failed to set process limit");
    }


    // =============================
    // TASK 3: SECOND FORK (FAIL TEST)
    // =============================
    sleep(1); // ensure first child is stable

    pid_t test_pid = fork();

    if (test_pid < 0) {
        if (errno == EAGAIN) {
            syslog(LOG_ERR, "Second fork failed: resource limit reached");
        } else {
            syslog(LOG_ERR, "Second fork failed: %s", strerror(errno));
        }
    }
    // =============================


    // =============================
    // TASK 3: TIMEOUT SETUP
    // =============================
    time_t last_response = time(NULL);


    // =============================
    // TASK 2: MAIN LOOP
    // =============================
    while (running) {

        int value = rand() % 100;
        write(pipe1[1], &value, sizeof(value));

        struct timespec ts = {1, 0};
        nanosleep(&ts, NULL);

        int sum;
        int n = read(pipe2[0], &sum, sizeof(sum));

        if (n > 0) {
            last_response = time(NULL);
            syslog(LOG_INFO, "Received sum: %d", sum);
        }
        else if (errno == EAGAIN) {
            syslog(LOG_INFO, "No data yet");
        }

        // TIMEOUT CHECK (increased)
        if (time(NULL) - last_response > 15) {
            syslog(LOG_ERR, "Child not responding, terminating");

            kill(child_pid, SIGTERM);
            waitpid(child_pid, NULL, 0);

            unlink("/tmp/mydaemon.pid");
            closelog();
            exit(EXIT_FAILURE);
        }
    }


    // =============================
    // TASK 2: CLEANUP
    // =============================
    syslog(LOG_INFO, "Shutting down daemon");

    kill(child_pid, SIGTERM);
    waitpid(child_pid, NULL, 0);

    close(pipe1[1]);
    close(pipe2[0]);

    unlink("/tmp/mydaemon.pid");

    closelog();
    exit(EXIT_SUCCESS);
}
