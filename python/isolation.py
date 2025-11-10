import os
from security import SecurityManager


class NamespaceManager:
    def __init__(self, uid: int, gid: int):
        self.uid = uid
        self.gid = gid

    def create_isolated_environment(self):
        # Создание новых пространств имен
        os.unshare(
            os.CLONE_NEWUSER |
            os.CLONE_NEWUTS |
            os.CLONE_NEWPID |
            os.CLONE_NEWNS |
            os.CLONE_NEWIPC |
            os.CLONE_NEWNET |
            os.CLONE_NEWCGROUP
        )
        print('Пространства имен созданы')

        # Настройка соответствия UID/GID
        self._setup_user_mapping()
        self._setup_group_mapping()

    def _setup_user_mapping(self):
        proc_path = '/proc/self'
        try:
            with open(proc_path + '/uid_map', 'w') as f:
                f.write(f'0 {self.uid} 1\n')
        except OSError as e:
            print(f"Ошибка при настройке UID mapping: {e}")
            return False

        print(f'UID mapping для {self.uid} установлен')
        return True

    def _setup_group_mapping(self):
        proc_path = '/proc/self'
        try:
            with open(proc_path + '/setgroups', 'w') as f:
                f.write('deny\n')
        except OSError as e:
            print(f"Ошибка при настройке setgroups: {e}")
            return False

        try:
            with open(proc_path + '/gid_map', 'w') as f:
                f.write(f'0 {self.gid} 1\n')
        except OSError as e:
            print(f"Ошибка при настройке GID mapping: {e}")
            return False

        print(f'GID mapping для {self.gid} установлен')
        return True

    def setup_process_isolation(self, hostname: str) -> bool:
        # Монтирование /proc
        if not self._mount_proc():
            return False

        # Установка hostname
        return self._set_hostname(hostname)

    def _mount_proc(self) -> bool:
        ret_code = os.system('mount --make-private -t proc proc /proc')
        if ret_code != 0:
            print("Не удалось смонтировать /proc")
            return False

        print('/proc успешно смонтирован')
        return True

    def _set_hostname(self, name: str) -> bool:
        ret_code = os.system(f"hostname {name}")
        if ret_code != 0:
            print(f"Не удалось установить hostname: {name}")
            return False

        print(f'Hostname {name} успешно установлен')
        return True