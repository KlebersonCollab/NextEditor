/// A docker.exe for test_ports.py, which has nothing but the container of fake_box.py.
#include "fake_box.h"

int wmain(int count, wchar_t** words) { return GiveToBox(count, words); }
