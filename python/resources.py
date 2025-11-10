import os


class ResourceManager:
    def __init__(self, target_pid: int):
        self.pid = target_pid


    def create_resource_group(self, group_name: str, memory_limit_mb: int, cpu_percentage: int) -> bool:
        group_path = f"/sys/fs/cgroup/{group_name}"
        os.makedirs(group_path, exist_ok=True)

        # Установка лимита памяти
        memory_limit_str = f"{memory_limit_mb}M"
        try:
            with open(f"{group_path}/memory.max", 'w') as f:
                f.write(memory_limit_str)
        except IOError as e:
            print(f"Ошибка при установке лимита памяти: {e}")
            return False

        # Установка лимита CPU
        period = 100_000
        quota = int(period * (cpu_percentage / 100))
        cpu_limit_str = f"{quota} {period}"
        try:
            with open(f"{group_path}/cpu.max", 'w') as f:
                f.write(cpu_limit_str)
        except IOError as e:
            print(f"Ошибка при установке лимита CPU: {e}")
            return False

        print(f"Лимит памяти: {memory_limit_mb}MB")
        print(f"Лимит CPU: {cpu_percentage}%")

        return True


    def assign_process_to_group(self, group_name: str, pid: int) -> bool:
        group_procs_path = f"/sys/fs/cgroup/{group_name}/cgroup.procs"

        try:
            with open(group_procs_path, 'w') as f:
                f.write(str(pid))
        except ProcessLookupError:
            print(f"Ошибка: Процесс с PID {pid} не существует")
            return False

        print(f"Процесс {pid} добавлен в группу {group_name}")

        return True


    def enforce_limits(self, name: str, mem_limit: int, cpu_usage: int):
        group_created = self.create_resource_group(name, mem_limit, cpu_usage)
        if group_created:
            self.assign_process_to_group(name, self.pid)