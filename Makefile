PYTHON ?= python3
CC ?= gcc
MANUSCRIPT_DIR ?= /home/utkarsh/manuscript
NUCLEUS_DIR ?= /home/utkarsh/nucleus

C_SRCS_COMMON := \
	kernel/src/plasma_sched.c \
	kernel/src/plasma_task.c \
	kernel/src/plasma_mpu.c \
	kernel/src/plasma_sync.c \
	kernel/src/plasma_mem.c \
	kernel/src/plasma_hil_ipc.c \
	kernel/src/plasma_timer.c \
	kernel/src/plasma_event.c \
	kernel/src/plasma_health.c \
	kernel/src/plasma_diag.c \
	drivers/plasma_uart_drv.c \
	drivers/plasma_timer_wdt_drv.c \
	drivers/plasma_hil_drv.c \
	drivers/plasma_periph_drv.c \
	drivers/plasma_flash_kv.c \
	drivers/plasma_bus_drv.c \
	services/shell/plasma_shell.c

.PHONY: sync build c_check c_test test clean

sync:
	$(PYTHON) scripts/sync_contracts.py --manuscript-dir $(MANUSCRIPT_DIR) --nucleus-dir $(NUCLEUS_DIR)

build:
	$(PYTHON) scripts/build_rtos.py --manuscript-dir $(MANUSCRIPT_DIR) --app all

c_check:
	$(CC) -std=c99 -Wall -Wextra -Werror -Iinclude -Iarch/ms32/include -fsyntax-only \
		arch/ms32/arch_context.c $(C_SRCS_COMMON)

c_test:
	mkdir -p build/c_test
	$(CC) -std=c99 -Wall -Wextra -Werror -pedantic -O1 -g -fsanitize=address,undefined \
		-DPLASMA_HOST_SIM -Iinclude -Iarch/host_sim -Iarch/ms32/include \
		arch/host_sim/plasma_host_hal.c $(C_SRCS_COMMON) tests/c_harness/test_plasma_c_suite.c \
		-o build/c_test/test_plasma_c_suite
	./build/c_test/test_plasma_c_suite

test:
	pytest -v

clean:
	rm -rf build .pytest_cache
