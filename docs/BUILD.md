# Інструкція зі збірки, прошивки та запуску (BUILD & Bring-Up)

**Проєкт:** Environmental Sensor Hub (Raspberry Pi 5 Model B Rev 1.1)  
**Buildroot:** `2026.02.3` (LTS) | **U-Boot:** `2026.01` | **Linux:** `6.12.61` | **Arch:** `aarch64` (`BCM2712 D0` + `RP1`)

---

## 1. Вимоги до хост-машини (Linux)

- Вільне місце на диску: **мінімум 15 ГБ** (рекомендовано 20+ ГБ з урахуванням кешу завантажень `dl/` та каталогу збірки `output/`).
- Необхідні пакети хоста:

```bash
sudo apt update
sudo apt install -y \
  sed make binutils build-essential diffutils gcc g++ bash patch gzip bzip2 \
  perl tar cpio unzip rsync file bc findutils wget git python3 libssl-dev \
  libncurses-dev picocom clang-format
```

*(Крос-тулчейн Bootlin glibc `aarch64` та хостові утиліти `dtc`, `mtools`, `dosfstools`, `genimage`, `mkimage`, `pkg-config` завантажуються і збираються самим Buildroot у `output/host/`.)*

---

## 2. Клонування Buildroot і збірка прошивки

Усі команди виконуються з кореня репозиторію:

```bash
# 1. Клонувати зафіксовану LTS-версію Buildroot 2026.02.3 (один раз)
./scripts/setup-buildroot.sh

# 2. Застосувати envhub_rpi5_defconfig і зібрати повний образ microSD
./scripts/build.sh
```

Або напряму через `make` без скриптів-обгорток:

```bash
export BR2_EXTERNAL="$PWD/br2-external"
export BR2_DL_DIR="$PWD/dl"
make -C buildroot O="$PWD/output" envhub_rpi5_defconfig
make -C buildroot O="$PWD/output"
```

### Команди для швидкої ітерації під час розробки

```bash
# Запустити unit- та інтеграційні тести C++ демона на хості (без плати)
make -C br2-external/package/env-sensor-hub/src test

# Перевірити стиль коду за .clang-format
clang-format --dry-run --Werror \
  br2-external/package/env-sensor-hub/src/include/*.hpp \
  br2-external/package/env-sensor-hub/src/src/*.cpp \
  br2-external/package/env-sensor-hub/src/tests/*.cpp

# Перезібрати тільки пакет env-sensor-hub і перепакувати образ
./scripts/build.sh env-sensor-hub-rebuild all

# Перезібрати ядро та DTS після зміни bcm2712d0-rpi-5-b-envhub.dts або linux.fragment
./scripts/build.sh linux-rebuild all

# Перезібрати U-Boot після зміни uboot.fragment
./scripts/build.sh uboot-rebuild all

# Повторно застосувати envhub_rpi5_defconfig після змін у defconfig
./scripts/build.sh defconfig
./scripts/build.sh
```

### Артефакти збірки в `output/images/`

| Файл | Розмір | Призначення |
|---|---:|---|
| `sdcard.img` | 256 МБ | Готовий образ microSD (offset 8M, Partition 1: `boot.vfat` 128 МБ, Partition 2: `rootfs.ext4` 120 МБ) |
| `u-boot.bin` | 566 КБ | Завантажувач U-Boot Proper `2026.01` (`rpi_arm64_defconfig` + `uboot.fragment`) |
| `boot.scr` | 1.5 КБ | Скомпільований U-Boot boot-скрипт із `boot.cmd` (`AArch64 Linux Script`) |
| `Image` | 24 МБ | 64-бітне ядро Linux `6.12.61` (`bcm2712_defconfig` + 4K pages + `linux.fragment`) |
| `bcm2712d0-rpi-5-b-envhub.dtb` | 78 КБ | Кастомний Device Tree для BCM2712 D0 (I2C1 BME280/BH1750, 1-Wire DS18B20, GPIO line names) |
| `rootfs.ext4` | 120 МБ | Коренева ФС (BusyBox init, `libgpiod2`, `i2c-tools`, `kmod`, `env-sensor-hub`, `S80envhub`) |

---

## 3. Запис образу на microSD

1. Вставте microSD (наприклад, 32 ГБ) у ПК і визначте ім'я блочного пристрою через `lsblk` (наприклад `/dev/sda` або `/dev/mmcblk0`, **не** розділ `/dev/sda1`!).
2. Запишіть образ через скрипт із перевірками, підтвердженням `YES` і автоматичним розмонтуванням розділів:

```bash
sudo ./scripts/flash-sd.sh /dev/sdX
```

Або вручну через `dd`:

```bash
sudo dd if=output/images/sdcard.img of=/dev/sdX bs=4M status=progress conv=fsync
sync
```

---

## 4. Підключення периферії та USB-UART (Raspberry Pi 5 Model B)

> **УВАГА:** Усі датчики, кнопки та USB-UART адаптер підключаються **виключно до рівнів 3.3 В**.

| Сигнал | Модуль | Фіз. пін RPi 5 | RP1 GPIO | Примітка |
|---|---|---:|---|---|
| `VCC (3.3V)` | Усі модули (`VCC` / `VIN`) | **Pin 17** | `3V3` | Константа `hw::kVccHeaderPin = 17` у `board_pins.hpp` |
| `GND` | Усі модули + `BH1750 ADDR` + `UART GND` | Pins 6, 9, 14, 20, 25, 30, 34, 39 | `GND` | Спільна земля |
| `UART0 TX` | USB-UART адаптер -> **`RX`** | **Pin 8** | `GPIO14` | `/dev/ttyAMA0`, `115200 8N1` |
| `UART0 RX` | USB-UART адаптер -> **`TX`** | **Pin 10** | `GPIO15` | `/dev/ttyAMA0`, `115200 8N1` |
| `I2C1 SDA` | BME280 `SDA` + BH1750 `SDA` | **Pin 3** | `GPIO2` | `/dev/i2c-1` (DesignWare I2C на RP1) |
| `I2C1 SCL` | BME280 `SCL` + BH1750 `SCL` | **Pin 5** | `GPIO3` | `/dev/i2c-1` (DesignWare I2C на RP1) |
| `1-Wire DQ` | KY-001 (DS18B20) `DQ` | **Pin 7** | `GPIO4` | Pull-up 4.7 кОм на модулі KY-001 + `bias-pull-up` у DTS |
| `BT1` | Кнопка 1 KY-004 (`S`) | **Pin 29** | `GPIO5` | Пауза/відновлення логування (active-low, pull-up) |
| `BT2` | Кнопка 2 KY-004 (`S`) | **Pin 13** | `GPIO27` | Миттєвий ручний замір у CSV (active-low, pull-up) |
| `G_LED` | Світлофор `G` (зелений) | **Pin 33** | `GPIO13` | `NORMAL` + 150 мс heartbeat на кожен запис CSV |
| `Y_LED` | Світлофор `Y` (жовтий) | **Pin 35** | `GPIO19` | `WARNING` (постійно) / `PAUSED` (1 Гц) |
| `R_LED` | Світлофор `R` (червоний) | **Pin 37** | `GPIO26` | `CRITICAL` (постійно) / `ERROR` (4 Гц) |

Також у `config.txt` і `/etc/inittab` увімкнено штатний 3-піновий JST-SH Debug UART (`/dev/ttyAMA10`, `115200 8N1`), який працює паралельно з `/dev/ttyAMA0`.

---

## 5. Перший запуск і перевірка на платі (Bring-Up)

Відкрийте UART-консоль на ПК перед подачею живлення на RPi 5:

```bash
sudo picocom -b 115200 /dev/ttyUSB0
```

### Етап A: Завантажувач U-Boot

У консолі з'явиться банер `U-Boot 2026.01`, після чого виконається `boot.scr`:

```text
=== RPi5 Environmental Sensor Hub: U-Boot Boot Script ===
Loading Linux kernel (Image) from SD card...
Kernel loaded from mmc 0:1 to ...
Using EEPROM-patched DTB at ...
DTB model: Raspberry Pi 5 Model B Rev 1.1 - Environmental Sensor Hub
```

*(За потреби перервіть автозавантаження будь-якою клавішею для діагностики: `mmcinfo`, `ls mmc 0:1`, `printenv`, `fdt addr ${fdt_addr}; fdt print /model`.)*

### Етап B: Перевірка Linux, Device Tree, датчиків, GPIO та демона

Дочекайтеся банера `/etc/issue` та увійдіть як `root` (без пароля):

```sh
# 1. Перевірка кастомного Device Tree
cat /proc/device-tree/model
# 2. Перевірка I2C1 (UU означає, що пристрій захоплений ядерним драйвером)
i2cdetect -y 1
# 3. Перевірка IIO sysfs (BME280 і BH1750)
grep . /sys/bus/iio/devices/iio:device*/name
cat /sys/bus/iio/devices/iio:device0/in_temp_input
cat /sys/bus/iio/devices/iio:device0/in_humidityrelative_input
cat /sys/bus/iio/devices/iio:device0/in_pressure_input
cat /sys/bus/iio/devices/iio:device1/in_illuminance_raw
cat /sys/bus/iio/devices/iio:device1/in_illuminance_scale
# 4. Перевірка 1-Wire sysfs (DS18B20)
ls /sys/bus/w1/devices/
cat /sys/bus/w1/devices/28-*/temperature
# 5. Перевірка GPIO та імен ліній з DTS
gpiodetect
gpioinfo gpiochip0 | grep -E 'BT1|BT2|G_LED|Y_LED|R_LED|DS18B20_DQ'
# 6. Перевірка сервісу, логів і постійного CSV
/etc/init.d/S80envhub status
cat /var/log/envhub.log
tail -f /var/lib/envhub/sensors.csv
# 7. Перевірка зупинки/перезапуску (при stop усі LED гаснуть)
/etc/init.d/S80envhub stop
/etc/init.d/S80envhub status
/etc/init.d/S80envhub start
```

Для інтерактивного тесту з докладним виводом у консоль зупиніть фоновий сервіс і запустіть бінарник напряму:

```sh
/etc/init.d/S80envhub stop
env-sensor-hub -v --interval-ms 3000
```

