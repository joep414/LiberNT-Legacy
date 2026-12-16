# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Physical memory view caching regression
# COPYRIGHT:   Copyright 2026 LiberNT

host_c_test(NAME mm.physical_view SOURCE t_physical_view.c COMPONENT ntoskrnl)
