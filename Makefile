CC = riscv64-unknown-elf-gcc
SIZE = riscv64-unknown-elf-size
QEMU = qemu-system-riscv32
CFLAGS_COMMON = -march=rv32imac_zicsr -mabi=ilp32 -ffreestanding -nostdlib -fstack-usage -T link.ld

all: fw_O0.elf fw_O2.elf bench_mitbih.elf

fw_O0.elf: start.S main.c link.ld
	$(CC) $(CFLAGS_COMMON) -O0 -g start.S main.c -lgcc -o $@

fw_O2.elf: start.S main.c link.ld
	$(CC) $(CFLAGS_COMMON) -O2 start.S main.c -lgcc -o $@

bench_mitbih.elf: start.S bench_mitbih.c mitbih_data.h link.ld
	$(CC) $(CFLAGS_COMMON) -O2 start.S bench_mitbih.c -lgcc -o $@

run_scenarios: fw_O2.elf
	$(SIZE) fw_O0.elf fw_O2.elf
	$(QEMU) -M virt -nographic -bios none -icount shift=0 -kernel fw_O2.elf

run_mitbih: bench_mitbih.elf
	$(SIZE) bench_mitbih.elf
	$(QEMU) -M virt -nographic -bios none -icount shift=0 -kernel bench_mitbih.elf

clean:
	rm -f *.elf *.su *.log
