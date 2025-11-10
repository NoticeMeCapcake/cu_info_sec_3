import os
import sys

from isolation import NamespaceManager
from resources import ResourceManager
from security import SecurityManager


def main():
    container_name = 'bash-container'
    memory_limit_mb = 10
    cpu_percent = 50
    command = "/bin/bash"
    args = []

    run_container(container_name, memory_limit_mb, cpu_percent, command, args)


def run_container(name: str, mem_limit: int, cpu_usage: int, cmd: str, arguments: list[str]):
    sync_pipe_read, sync_pipe_write = os.pipe()

    child_pid = os.fork()
    if child_pid == 0:
        os.close(sync_pipe_read)

        current_uid = os.getuid()
        current_gid = os.getgid()

        # Создание изолированного окружения
        ns_manager = NamespaceManager(current_uid, current_gid)
        ns_manager.create_isolated_environment()

        container_process_pid = os.fork()
        if container_process_pid == 0:
            # Подготовка окружения контейнера
            if not ns_manager.setup_process_isolation(name):
                sys.exit(1)

            # Запуск команды в изолированном процессе
            run_command_in_namespace(cmd, arguments)
        else:
            # Отправка PID контейнера родительскому процессу
            os.write(sync_pipe_write, container_process_pid.to_bytes(4, 'little'))
            os.close(sync_pipe_write)

            print('Ожидание завершения процесса контейнера')
            finished_pid, exit_status = os.waitpid(container_process_pid, 0)
            print(f"Процесс контейнера {finished_pid} завершился с кодом {exit_status}")
    else:
        # Получение PID контейнера от дочернего процесса
        os.close(sync_pipe_write)
        container_pid_bytes = os.read(sync_pipe_read, 4)
        container_pid = int.from_bytes(container_pid_bytes, 'little')
        os.close(sync_pipe_read)
        print('PID контейнера:', container_pid)

        # Управление ресурсами контейнера
        resource_manager = ResourceManager(container_pid)
        if is_root():
            resource_manager.enforce_limits(name, mem_limit, cpu_usage)

        # Ожидание завершения дочернего процесса
        finished_pid, exit_status = os.waitpid(child_pid, 0)
        print(f"Вспомогательный процесс {finished_pid} завершился с кодом {exit_status}")


def is_root() -> bool:
    return os.geteuid() == 0


def run_command_in_namespace(command: str, args: list[str]):
    print('Вход в изолированный процесс')

    with SecurityManager() as sec:
        sec.apply_to_current_process()
        print('Безопасность настроена')

        try:
            os.execve(command, [command] + args, os.environ)
        except FileNotFoundError:
            print(f"Ошибка: команда {command} не найдена")
            sys.exit(1)
        except PermissionError:
            print(f"Ошибка: нет прав для выполнения {command}")
            sys.exit(1)


if __name__ == "__main__":
    main()