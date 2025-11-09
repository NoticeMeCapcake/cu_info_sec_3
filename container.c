#define _GNU_SOURCE

#include <sched.h>
#include <sys/wait.h>
#include <sys/mount.h>
#include <sys/capability.h>
#include <sys/prctl.h>
#include <unistd.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <signal.h>
#include <fcntl.h>
#include <limits.h>
#include <errno.h>

#define STACK_SIZE (1024 * 1024)
static char child_stack[STACK_SIZE];

// Глобальные переменные для хранения аргументов командной строки
static char **g_argv;
static pid_t child_pid;

// Структура для хранения параметров cgroups
struct cgroup_config {
    long memory_limit;  // в байтах
    int cpu_quota;      // в микросекундах
    int cpu_period;     // в микросекундах
};

// Функция для записи значения в файл
int write_to_file(const char *path, const char *value) {
    int fd = open(path, O_WRONLY);
    if (fd == -1) {
        perror("open");
        return -1;
    }

    ssize_t result = write(fd, value, strlen(value));
    close(fd);

    if (result == -1) {
        perror("write");
        return -1;
    }

    return 0;
}

// Функция для настройки cgroups
int setup_cgroups(pid_t pid, struct cgroup_config *config) {
    char cgroup_path[PATH_MAX];
    char pid_str[32];

    // Преобразуем PID в строку
    snprintf(pid_str, sizeof(pid_str), "%d", pid);

    // Создаем директории для cgroups (если они не существуют)
    // Память
    if (mkdir("/sys/fs/cgroup/memory/my_container", 0755) == -1 && errno != EEXIST) {
        perror("mkdir /sys/fs/cgroup/memory/my_container");
        return -1;
    }

    // CPU
    if (mkdir("/sys/fs/cgroup/cpu/my_container", 0755) == -1 && errno != EEXIST) {
        perror("mkdir /sys/fs/cgroup/cpu/my_container");
        return -1;
    }

    // Устанавливаем лимит памяти
    if (config->memory_limit > 0) {
        snprintf(cgroup_path, sizeof(cgroup_path),
                 "/sys/fs/cgroup/memory/my_container/memory.limit_in_bytes");
        snprintf(pid_str, sizeof(pid_str), "%ld", config->memory_limit);
        if (write_to_file(cgroup_path, pid_str) != 0) {
            fprintf(stderr, "Failed to set memory limit\n");
            return -1;
        }
    }

    // Устанавливаем CPU квоту
    if (config->cpu_quota > 0) {
        snprintf(cgroup_path, sizeof(cgroup_path),
                 "/sys/fs/cgroup/cpu/my_container/cpu.cfs_quota_us");
        snprintf(pid_str, sizeof(pid_str), "%d", config->cpu_quota);
        if (write_to_file(cgroup_path, pid_str) != 0) {
            fprintf(stderr, "Failed to set CPU quota\n");
            return -1;
        }
    }

    // Устанавливаем CPU период
    if (config->cpu_period > 0) {
        snprintf(cgroup_path, sizeof(cgroup_path),
                 "/sys/fs/cgroup/cpu/my_container/cpu.cfs_period_us");
        snprintf(pid_str, sizeof(pid_str), "%d", config->cpu_period);
        if (write_to_file(cgroup_path, pid_str) != 0) {
            fprintf(stderr, "Failed to set CPU period\n");
            return -1;
        }
    }

    // Добавляем процесс в cgroup памяти
    snprintf(cgroup_path, sizeof(cgroup_path),
             "/sys/fs/cgroup/memory/my_container/cgroup.procs");
    if (write_to_file(cgroup_path, pid_str) != 0) {
        fprintf(stderr, "Failed to add process to memory cgroup\n");
        return -1;
    }

    // Добавляем процесс в cgroup CPU
    snprintf(cgroup_path, sizeof(cgroup_path),
             "/sys/fs/cgroup/cpu/my_container/cgroup.procs");
    if (write_to_file(cgroup_path, pid_str) != 0) {
        fprintf(stderr, "Failed to add process to CPU cgroup\n");
        return -1;
    }

    return 0;
}

// Функция для ограничения capabilities
int drop_capabilities() {
    cap_t caps = cap_init();
    if (caps == NULL) {
        perror("cap_init");
        return -1;
    }

    // Очищаем все capabilities
    if (cap_clear(caps) != 0) {
        perror("cap_clear");
        cap_free(caps);
        return -1;
    }

    // Устанавливаем только минимально необходимые capabilities
    cap_value_t cap_list[] = {
        CAP_SETGID,      // возможность изменять GID
        CAP_SETUID,      // возможность изменять UID
        CAP_CHOWN,       // возможность изменять владельца файлов
        CAP_FOWNER       // возможность обходить проверки владельца
    };

    int num_caps = sizeof(cap_list) / sizeof(cap_list[0]);

    if (cap_set_flag(caps, CAP_EFFECTIVE, num_caps, cap_list, CAP_SET) != 0 ||
        cap_set_flag(caps, CAP_PERMITTED, num_caps, cap_list, CAP_SET) != 0 ||
        cap_set_flag(caps, CAP_INHERITABLE, num_caps, cap_list, CAP_SET) != 0) {
        perror("cap_set_flag");
        cap_free(caps);
        return -1;
    }

    // Применяем capabilities к текущему процессу
    if (cap_set_proc(caps) != 0) {
        perror("cap_set_proc");
        cap_free(caps);
        return -1;
    }

    cap_free(caps);
    return 0;
}

// Функция для настройки изоляции в дочернем процессе
int setup_isolation() {
    // Устанавливаем новый hostname в UTS namespace
    if (sethostname("container", 9) != 0) {
        perror("sethostname");
        return -1;
    }

    // Монтируем новую root файловую систему для изоляции
    if (mount(NULL, "/", NULL, MS_SLAVE | MS_REC, NULL) != 0) {
        perror("mount MS_SLAVE");
        return -1;
    }

    // Создаем временную директорию для rootfs
    if (mkdir("/tmp/container_rootfs", 0755) == -1 && errno != EEXIST) {
        perror("mkdir container_rootfs");
        return -1;
    }

    // Монтируем tmpfs в эту директорию
    if (mount("none", "/tmp/container_rootfs", "tmpfs", 0, NULL) != 0) {
        perror("mount tmpfs");
        return -1;
    }

    // Создаем базовые директории
    char dirs[][64] = {"/tmp/container_rootfs/proc", "/tmp/container_rootfs/dev",
                       "/tmp/container_rootfs/sys", "/tmp/container_rootfs/tmp"};

    for (int i = 0; i < 4; i++) {
        if (mkdir(dirs[i], 0755) == -1 && errno != EEXIST) {
            perror("mkdir in container rootfs");
            return -1;
        }
    }

    // Монтируем proc в изолированную файловую систему
    if (mount("proc", "/tmp/container_rootfs/proc", "proc", 0, NULL) != 0) {
        perror("mount proc");
        return -1;
    }

    // Монтируем sysfs
    if (mount("sysfs", "/tmp/container_rootfs/sys", "sysfs", 0, NULL) != 0) {
        perror("mount sysfs");
        return -1;
    }

    // Монтируем devtmpfs
    if (mount("devtmpfs", "/tmp/container_rootfs/dev", "devtmpfs",
              MS_NOSUID, "mode=755") != 0) {
        perror("mount devtmpfs");
        return -1;
    }

    // Меняем root директорию
    if (chroot("/tmp/container_rootfs") != 0) {
        perror("chroot");
        return -1;
    }

    // Меняем рабочую директорию на корень
    if (chdir("/") != 0) {
        perror("chdir");
        return -1;
    }

    return 0;
}

// Функция дочернего процесса
int child_func(void *arg) {
    // Устанавливаем привилегии root в user namespace
    if (setuid(0) != 0 || setgid(0) != 0) {
        perror("setuid/setgid");
        return -1;
    }

    // Ограничиваем capabilities
    if (drop_capabilities() != 0) {
        fprintf(stderr, "Failed to drop capabilities\n");
        return -1;
    }

    // Настраиваем изоляцию
    if (setup_isolation() != 0) {
        fprintf(stderr, "Failed to setup isolation\n");
        return -1;
    }

    // Запускаем переданную команду
    if (execvp(g_argv[0], g_argv) == -1) {
        perror("execvp failed");
        return -1;
    }

    return 0;
}

// Функция для очистки cgroups при завершении
void cleanup_cgroups() {
    if (child_pid > 0) {
        char cgroup_path[PATH_MAX];
        char pid_str[32];
        snprintf(pid_str, sizeof(pid_str), "%d", child_pid);

        // Удаляем процесс из cgroups
        snprintf(cgroup_path, sizeof(cgroup_path),
                 "/sys/fs/cgroup/memory/my_container/cgroup.procs");
        write_to_file(cgroup_path, pid_str);

        snprintf(cgroup_path, sizeof(cgroup_path),
                 "/sys/fs/cgroup/cpu/my_container/cgroup.procs");
        write_to_file(cgroup_path, pid_str);
    }
}

// Обработчик сигнала для очистки
void signal_handler(int sig) {
    cleanup_cgroups();
    exit(0);
}

int main(int argc, char *argv[]) {
    if (argc < 2) {
        fprintf(stderr, "Usage: %s <command> [args...]\n", argv[0]);
        fprintf(stderr, "Optional: %s -m <memory_limit_bytes> -c <cpu_quota> -p <cpu_period> <command> [args...]\n", argv[0]);
        return 1;
    }

    // Парсим аргументы для cgroups
    struct cgroup_config config = {0, 0, 100000}; // по умолчанию 100ms период

    int arg_offset = 1;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-m") == 0 && i + 1 < argc) {
            config.memory_limit = atol(argv[i + 1]);
            i++;
        } else if (strcmp(argv[i], "-c") == 0 && i + 1 < argc) {
            config.cpu_quota = atoi(argv[i + 1]);
            i++;
        } else if (strcmp(argv[i], "-p") == 0 && i + 1 < argc) {
            config.cpu_period = atoi(argv[i + 1]);
            i++;
        } else {
            arg_offset = i;
            break;
        }
    }

    g_argv = &argv[arg_offset];

    // Устанавливаем обработчик сигнала для очистки
    signal(SIGINT, signal_handler);
    signal(SIGTERM, signal_handler);

    // Создаем дочерний процесс в изолированной среде
    int flags = CLONE_NEWPID | CLONE_NEWNET | CLONE_NEWNS |
                CLONE_NEWUTS | CLONE_NEWIPC | CLONE_NEWUSER | CLONE_NEWCGROUP;

    child_pid = clone(child_func, child_stack + STACK_SIZE, flags, NULL);

    if (child_pid == -1) {
        perror("clone");
        return 1;
    }

    printf("Container started with PID: %d\n", child_pid);

    // Настраиваем cgroups для дочернего процесса
    if (setup_cgroups(child_pid, &config) != 0) {
        fprintf(stderr, "Failed to setup cgroups\n");
        kill(child_pid, SIGKILL);
        waitpid(child_pid, NULL, 0);
        return 1;
    }

    printf("Cgroups configured for PID: %d\n", child_pid);
    printf("Memory limit: %ld bytes, CPU quota: %dus, CPU period: %dus\n",
           config.memory_limit, config.cpu_quota, config.cpu_period);

    // Ждем завершения дочернего процесса
    int status;
    waitpid(child_pid, &status, 0);

    printf("Container exited with status: %d\n", WEXITSTATUS(status));

    // Очищаем cgroups
    cleanup_cgroups();

    return 0;
}