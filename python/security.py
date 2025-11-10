import ctypes
import ctypes.util
from typing import Iterable


caps = ctypes.CDLL(ctypes.util.find_library('cap'))

cap_value_t = ctypes.c_int
cap_flag_t = ctypes.c_int
cap_flag_value_t = ctypes.c_int
cap_t = ctypes.c_void_p


# Настройка типов аргументов и возвращаемых значений
caps.cap_init.argtypes = []
caps.cap_init.restype = cap_t

caps.cap_free.argtypes = [ctypes.c_void_p]
caps.cap_free.restype = ctypes.c_int

caps.cap_from_name.argtypes = [ctypes.c_char_p, ctypes.POINTER(cap_value_t)]
caps.cap_from_name.restype = ctypes.c_int

caps.cap_to_name.argtypes = [cap_value_t]
caps.cap_to_name.restype = ctypes.c_char_p

caps.cap_get_flag.argtypes = [cap_t, cap_value_t, cap_flag_t, ctypes.POINTER(cap_flag_value_t)]
caps.cap_get_flag.restype = ctypes.c_int

caps.cap_set_flag.argtypes = [cap_t, cap_flag_t, ctypes.c_int, ctypes.POINTER(cap_value_t), cap_flag_value_t]
caps.cap_set_flag.restype = ctypes.c_int

caps.cap_get_proc.argtypes = []
caps.cap_get_proc.restype = cap_t

caps.cap_set_proc.argtypes = [cap_t]
caps.cap_set_proc.restype = ctypes.c_int


class SecurityManager:
    def __init__(self):
        self.capabilities = None


    def apply_to_current_process(self) -> None:
        result = caps.cap_set_proc(self.capabilities)
        if result == -1:
            raise RuntimeError("Не удалось применить capabilities к процессу")

    def __enter__(self):
        self.capabilities = caps.cap_init()
        if not self.capabilities:
            raise RuntimeError("Не удалось инициализировать capabilities")
        return self

    def __exit__(self, exc_type, exc_value, traceback):
        if self.capabilities:
            caps.cap_free(self.capabilities)
            self.capabilities = None

        if exc_type:
            print(exc_type, exc_value, traceback)