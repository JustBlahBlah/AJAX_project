# Raspberry Pi 5 Model B - Environmental Sensor Hub

Автономний вбудований Linux-пристрій збору параметрів середовища (**I2C + 1-Wire + GPIO**), побудований на **Buildroot (`BR2_EXTERNAL`)**, **Das U-Boot**, власному ядрі Linux із кастомним **Device Tree** та userspace-демоні на **C++17** (`libgpiod` v2 + IIO/1-Wire `sysfs`).

## Апаратна конфігурація

- **Плата:** Raspberry Pi 5.
- **Датчики:**
  - **BME280** (GY-BME280, chip ID `0x60`) - температура, вологість, тиск (`I2C1`, адреса `0x76`, IIO `bmp280-i2c`)
  - **BH1750** (GY-302, `ADDR -> GND`) - освітленість у люксах (`I2C1`, адреса `0x23`, IIO `bh1750`)
  - **DS18B20** (KY-001) - температура (`1-Wire` на `GPIO4`, `w1-gpio` + `w1_therm`)
- **Індикація та керування (`libgpiod` v2 на `/dev/gpiochip0` `[pinctrl-rp1]`):**
  - Триколірний світлофор (`G_LED` = `GPIO13`, `Y_LED` = `GPIO19`, `R_LED` = `GPIO26`)
  - Дві кнопки KY-004 (`BT1` = `GPIO5` пауза/відновлення, `BT2` = `GPIO27` ручний замір, edge IRQ + debounce 50 мс)
- **Живлення периферії:** `3.3V` (фізичний Pin 17 - зафіксовано константою `hw::kVccHeaderPin = 17` у [board\_pins.hpp](br2-external/package/env-sensor-hub/src/include/board_pins.hpp))
- **Консоль налагодження:** USB-UART TTL 3.3 В на 40-pin роз'ємі: Pin 8 (`TXD0/GPIO14`), Pin 10 (`RXD0/GPIO15`), Pin 6 (`GND`) -> `/dev/ttyAMA0`, `115200 8N1` (також активний JST-SH Debug UART `/dev/ttyAMA10`)

## Структура репозиторію

```text
.
├── .clang-format                          # Стиль форматування C++17
├── docs/
│   ├── BUILD.md                           # Повна інструкція збірки, прошивки та перевірки на платі
│   └── DESIGN.md                          # Архітектурний документ
├── scripts/
│   ├── setup-buildroot.sh                 # Клонування зафіксованого тегу Buildroot 2026.02.3 LTS
│   ├── build.sh                           # Збірка образу прошивки 
│   └── flash-sd.sh                        # Безпечний запис output/images/sdcard.img на microSD
└── br2-external/                          # Дерево BR2_EXTERNAL (name: ENVHUB)
    ├── external.desc, external.mk, Config.in
    ├── configs/envhub_rpi5_defconfig      # Конфігурація Buildroot
    ├── board/envhub/raspberrypi5/
    │   ├── dts/broadcom/bcm2712d0-rpi-5-b-envhub.dts  # Мінімальний кастомний DTS
    │   ├── linux.fragment                 # Вбудовані драйвери I2C (RP1 DW), IIO, 1-Wire, GPIO cdev
    │   ├── uboot.fragment                 # Конфігурація U-Boot 2026.01 (bootdelay=3, boot.scr, fdt/gpio)
    │   ├── boot.cmd                       # Скрипт завантаження U-Boot -> boot.scr
    │   ├── config.txt / cmdline.txt       # Конфігурація RPi 5 SPI EEPROM bootloader
    │   ├── genimage.cfg.in                # Розмітка sdcard.img (boot.vfat 128M + rootfs.ext4 120M)
    │   ├── post-build.sh / post-image.sh  # Хуки фіналізації rootfs та генерації образу
    │   └── rootfs_overlay/
    │       ├── etc/init.d/S80envhub       # BusyBox SysV init-скрипт (start|stop|restart|status)
    │       ├── etc/default/envhub         # Конфігурація інтервалу, порогів FSM і шляхів логів
    │       └── etc/issue                  # Інформаційний банер UART-консолі
    └── package/env-sensor-hub/            # Пакет Buildroot + вихідний код C++17 демона
        ├── Config.in, env-sensor-hub.mk
        └── src/                           # C++17 код + Makefile + 7 unit/інтеграційних тестів
```

## Швидкий старт

```bash
# 1. Запустити unit- та інтеграційні тести C++ демона на хості (без плати)
make -C br2-external/package/env-sensor-hub/src test

# 2. Клонувати Buildroot 2026.02.3 і зібрати образ sdcard.img
./scripts/setup-buildroot.sh
./scripts/build.sh

# 3. Записати образ на microSD (замініть /dev/sdX на блочний пристрій вашої карти)
sudo ./scripts/flash-sd.sh /dev/sdX
```

Детальні інструкції збірки, підключення периферії та налагодження дивіться у [docs/BUILD.md](docs/BUILD.md).

## Чек-лист живої демонстрації

1. **Завантаження по UART (`picocom -b 115200 /dev/ttyUSB0`):**
   - Подати живлення на RPi 5, показати банер `U-Boot 2026.01`, 3-секундне вікно `bootdelay`, виконання `boot.scr`, завантаження Linux `6.12.61`, `Starting env-sensor-hub: OK` та банер `/etc/issue`.
   - Звернути увагу, що `G_LED` загоряється і блимає (150 мс heartbeat) ще до входу користувача в систему.
2. **Підтвердження DTS, драйверів і датчиків (логін `root` без пароля):**
   - `cat /proc/device-tree/model`
   - `i2cdetect -y 1` (показати `UU` на `0x23` та `0x76` - адреси зайняті ядерними драйверами `bh1750` і `bmp280-i2c`)
   - `grep . /sys/bus/iio/devices/iio:device*/name` та `ls /sys/bus/w1/devices/` (`28-*`)
   - `gpioinfo gpiochip0 | grep -E 'BT1|BT2|G_LED|Y_LED|R_LED|DS18B20_DQ'`
3. **Робота сервісу, FSM і кнопок:**
   - `/etc/init.d/S80envhub status` і `tail -f /var/lib/envhub/sensors.csv` (рядки з'являються кожні 5 с, `G_LED` дає короткий проблиск на кожному записі).
   - **WARNING:** прикрити `BH1750` пальцем (`lux < 50`) -> загоряється `Y_LED` постійно, у CSV статус `WARNING`; прибрати палець -> повернення в `NORMAL` (`G_LED`).
   - **PAUSED (`BT1`, Pin 29):** натиснути `BT1` -> `Y_LED` повільно блимає 1 Гц, періодичні записи `TIMER` зупиняються.
   - **Ручний замір (`BT2`, Pin 13):** натиснути `BT2` (можна прямо на паузі) -> миттєво з'являється рядок із `trigger=BUTTON`.
   - Повторно натиснути `BT1` -> вихід із паузи, негайний рядок `RESUME` і відновлення таймера.
   - **Відмовостійкість (`ERROR`):** коротко вийняти провід даних `DS18B20` -> `R_LED` швидко блимає 4 Гц, демон не падає і пише `ERROR,DS18B20_READ_ERR` (BME280 та BH1750 продовжують писатися). Вставити провід назад -> автоматичне відновлення в `NORMAL`.
4. **Чисте керування сервісом і збереження даних:**
   - `/etc/init.d/S80envhub stop` (усі 3 світлодіоди гаснуть) -> `/etc/init.d/S80envhub start` -> `reboot` -> перевірити `cat /var/lib/envhub/sensors.csv` (усі попередні записи збереглися на `ext4`).
