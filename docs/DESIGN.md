# Design Document: Environmental Sensor Hub (Raspberry Pi 5 Model B)

**Версія:** 1.0  
**Платформа:** Raspberry Pi 5 Model B Rev 1.1 (`BCM2712 D0` + `RP1`, quad-core ARM Cortex-A76, `aarch64`)  
**Стек:** Buildroot `2026.02.3` (`BR2_EXTERNAL`), Das U-Boot `2026.01`, Linux Kernel `6.12.61` (`raspberrypi/linux`, `bcm2712` + 4K pages), Custom DTS, BusyBox `init`, C++17 userspace daemon (`libgpiod2` + IIO/1-Wire `sysfs`)

---

## 1. Мета проєкту та ключові вимоги

Мета проєкту: розробити автономний вбудований Linux-пристрій збору параметрів навколишнього середовища на основі власного мінімалістичного образу ОС (Buildroot), власного завантажувача (U-Boot), кастомного ядра Linux і Device Tree та відмовостійкого userspace-демона.

### Функціональні та системні вимоги
- **Відтворювана система збірки:** окреме дерево `BR2_EXTERNAL` (`br2-external/`, ім'я `ENVHUB`) без модифікації upstream Buildroot; зафіксований тег `2026.02.3` та хеші завантажень (`BR2_DOWNLOAD_FORCE_CHECK_HASHES=y`).
- **Повний ланцюг завантаження:** SPI EEPROM bootloader RPi 5 -> U-Boot `2026.01` (`u-boot.bin` + `boot.scr`) -> Linux `6.12.61` (`Image`) + мінімальний кастомний DTB -> BusyBox `init`.
- **Три незалежні апаратні підсистеми:**
  1. **I2C (`i2c1` на `RP1`):** датчик температури, вологості й тиску **BME280** (`0x76`) та датчик освітленості **BH1750** (`0x23`), обидва через ядерну підсистему **IIO**.
  2. **1-Wire (`w1-gpio`):** цифровий термометр **DS18B20** (`GPIO4`, Pin 7) через ядерні драйвери `w1-gpio` + `w1_therm`.
  3. **GPIO (`/dev/gpiochip0`, `pinctrl-rp1`):** триколірний світлофор (`G_LED`, `Y_LED`, `R_LED`) і дві тактильні кнопки (`BT1`, `BT2`) через сучасний **character device uAPI v2 (`libgpiod2`)** з апаратними перериваннями по фронту (edge IRQ) та антидребезгом.
- **Автономність та надійність даних:** автозапуск під BusyBox `init` (`/etc/init.d/S80envhub`), збереження вимірювань у постійний CSV-файл `/var/lib/envhub/sensors.csv` на `ext4` з викликом `fsync()` після кожного запису, стійкість до фізичного відключення датчика з автоматичним відновленням.

---

## 2. Загальна архітектура системи

```text
+-------------------------------------------------------------------------+
|                    Userspace (Buildroot RootFS, ext4)                   |
|                                                                         |
|  BusyBox init (PID 1) -> /etc/init.d/rcS -> /etc/init.d/S80envhub       |
|                                                 | (/etc/default/envhub) |
|                                                 v                       |
|  +-------------------------------------------------------------------+  |
|  |                  /usr/bin/env-sensor-hub                          |  |
|  |  +-------------------+  +-------------------+  +---------------+  |  |
|  |  | SysfsSensorReader |  |   HubService      |  |   CsvLogger   |  |  |
|  |  | - IIO: BME280     |->| - poll() loop     |->| /var/lib/     |  |  |
|  |  | - IIO: BH1750     |  | - 5-state FSM     |  | envhub/       |  |  |
|  |  | - W1:  DS18B20    |  | - signalfd        |  | sensors.csv   |  |  |
|  |  +-------------------+  +---------+---------+  +---------------+  |  |
|  |                                   |                               |  |
|  |                         +---------v---------+                     |  |
|  |                         | LibgpiodController|                     |  |
|  |                         | (libgpiod v2 API) |                     |  |
|  |                         +---------+---------+                     |  |
|  +-----------------------------------|-------------------------------+  |
+--------------------------------------|----------------------------------+
           | sysfs (/sys/bus/iio, w1)  | ioctl + poll (/dev/gpiochip0)
+----------v---------------------------v----------------------------------+
|            Linux Kernel 6.12.61 (ARM64, bcm2712 + 4K + fragment)        |
|  +-------------+   +----------------+   +----------------------------+  |
|  | IIO drivers |   | 1-Wire drivers |   | gpiolib-cdev v2 + pinctrl  |  |
|  | bmp280-i2c  |   | w1-gpio        |   | pinctrl-rp1 (54 lines)     |  |
|  | bh1750      |   | w1_therm       |   | (edge IRQ + debounce)      |  |
|  +------+------+   +-------+--------+   +-------------+--------------+  |
|         | i2c-designware-platform (RP1)               |                 |
+---------+------------------+--------------------------+-----------------+
          | GPIO2/3 (I2C1)   | GPIO4 (1-Wire)           | GPIO5,27,13,19,26
+---------v------------------v--------------------------v-----------------+
|       Hardware Layer (Raspberry Pi 5 Rev 1.1: BCM2712 D0 -> PCIe -> RP1)|
|   BME280 (0x76)  BH1750 (0x23)   DS18B20 (KY-001)   BT1/BT2   G/Y/R LED |
+-------------------------------------------------------------------------+
```

У **Raspberry Pi 5** усі користувацькі інтерфейси 40-pin роз'єму (I2C, UART, GPIO) винесено у власний південний міст **`RP1`**, підключений до процесора `BCM2712` по шині PCIe. Тому I2C1 обслуговується драйвером Synopsys DesignWare (`i2c-designware-platform`), а 40-pin GPIO - контролером `pinctrl-rp1` (`/dev/gpiochip0`, 54 лінії).

---

## 3. Апаратна схема та призначення пінів

Живлення всіх периферійних модулів: **3.3 В** із фізичного Pin 17 (`envhub::hw::kVccHeaderPin = 17` у [board\_pins.hpp](../br2-external/package/env-sensor-hub/src/include/board_pins.hpp)).

| Підсистема | Пристрій | Фізичні піни | RP1 GPIO | Деталі реалізації |
|---|---|---:|---|---|
| **I2C1** | BME280 (chip ID `0x60`) | Pin 3 (`SDA`), Pin 5 (`SCL`) | `GPIO2`, `GPIO3` | Адреса `0x76`, 100 кГц, апаратні pull-up на платі |
| **I2C1** | BH1750 (GY-302) | Pin 3 (`SDA`), Pin 5 (`SCL`) | `GPIO2`, `GPIO3` | Пін `ADDR` з'єднаний із `GND` -> адреса `0x23` |
| **1-Wire** | DS18B20 (KY-001) | Pin 7 (`DQ`) | `GPIO4` | Pull-up 4.7 кОм на модулі + `bias-pull-up` у DTS |
| **GPIO In** | Кнопка `BT1` (KY-004) | Pin 29 (`S`) | `GPIO5` | Active-low, внутрішній pull-up + debounce 50 мс (`PauseToggle`) |
| **GPIO In** | Кнопка `BT2` (KY-004) | Pin 13 (`S`) | `GPIO27` | Active-low, внутрішній pull-up + debounce 50 мс (`ForceSample`) |
| **GPIO Out** | Світлофор `G / Y / R` | Pins 33, 35, 37 | `GPIO13`, `19`, `26` | Спільний катод, active-high, вбудовані обмежувальні резистори |
| **UART0** | USB-UART TTL (3.3 В) | Pin 8 (`TX`), Pin 10 (`RX`), Pin 6 (`GND`) | `GPIO14`, `GPIO15` | Консоль Linux `/dev/ttyAMA0` (`115200 8N1`), також активний `/dev/ttyAMA10` |

---

## 4. Ланцюг завантаження і структура `sdcard.img`

Образ `output/images/sdcard.img` (256 МБ) створюється утилітою `genimage` (з параметрами, сумісними з RPi 5 EEPROM: `disk-signature = 0x52504935`, вирівнювання розділу 1 за зміщенням `offset = 8M`):
1. **Partition 1 (`boot.vfat`, MBR `0x0C` FAT32, 128 МБ, bootable):** `config.txt`, `cmdline.txt`, каталог `overlays/` (включно з `bcm2712d0.dtbo` і `overlay_map.dtb`), `u-boot.bin`, `boot.scr`, `Image`, `bcm2712d0-rpi-5-b-envhub.dtb` і базові DTB для RPi 5.
2. **Partition 2 (`rootfs.ext4`, MBR `0x83` ext4, 120 МБ):** коренева файлова система Buildroot.

### Послідовність етапів завантаження
1. **BCM2712 Boot ROM -> Onboard SPI EEPROM bootloader:** первинний завантажувач повністю розміщений у вбудованій SPI EEPROM. Він ініціалізує LPDDR4X RAM, читає `config.txt` і `cmdline.txt` з `boot.vfat`, завантажує наш `bcm2712d0-rpi-5-b-envhub.dtb` (ревізія `D0` обов'язкова для RPi 5 Rev 1.1), застосовує оверлеї `uart0=on` та `uart0_console`, записує обсяг RAM, налаштування PCIe/RP1 та `/chosen/bootargs` (`numa=fake=8`, `pci=pcie_bus_safe`, `iommu_dma_numa_policy=interleave`), після чого запускає `kernel=u-boot.bin` з адресою пропатченого DTB у регістрі `x0` (`${fdt_addr}`).
2. **Das U-Boot `2026.01` (`rpi_arm64_defconfig` + `uboot.fragment`):** у фрагменті вимкнено несумісний із BCM2712 preboot-сканер PCI/USB/Video, задано `CONFIG_BOOTDELAY=3` та явну команду завантаження `boot.scr` з `mmc 0:1`.
3. **`boot.scr` (з `boot.cmd`):** завантажує `Image` у `${kernel_addr_r}`, зчитує модель плати з DTB, **зберігає EEPROM-аргументи `/chosen/bootargs`** через `fdt get value eeprom_bootargs /chosen bootargs` і передає керування ядру командою `booti ${kernel_addr_r} - ${fdt_addr}`.
4. **Linux Kernel `6.12.61` + BusyBox `init`:** ініціалізує `BCM2712`, PCIe-міст до `RP1`, вбудовані драйвери датчиків і GPIO, монтує `rootfs.ext4`, запускає PID 1 (`/sbin/init`) -> `/etc/init.d/rcS` -> `/etc/init.d/S80envhub start` та `getty` на `ttyAMA10` і `ttyAMA0`.

---

## 5. Кастомний Device Tree і конфігурація ядра

### Мінімальний DTS (`bcm2712d0-rpi-5-b-envhub.dts`)
Підключається в Buildroot через `BR2_LINUX_KERNEL_CUSTOM_DTS_DIR` і включає базовий опис ревізії D0, додаючи виключно проєктні зміни:
- **`model`:** `"Raspberry Pi 5 Model B Rev 1.1 - Environmental Sensor Hub"`.
- **`&i2c1`:** `status = "okay"`, `clock-frequency = <100000>`, вузли `bme280@76` (`compatible = "bosch,bme280"`) та `bh1750@23` (`compatible = "rohm,bh1750"`).
- **`onewire-ds18b20`:** `compatible = "w1-gpio"`, `gpios = <&rp1_gpio 4 GPIO_ACTIVE_HIGH>`, `pinctrl-0 = <&w1_gpio4_pins>` (з `bias-pull-up`) і специфічна для RPi 5 властивість **`raspberrypi,delay-needs-poll;`** для точних мікросекундних затримок 1-Wire через PCIe-міст RP1.
- **`&rp1_gpio`:** таблиця `gpio-line-names` на всі 54 лінії контролера з іменами `"I2C1_SDA"`, `"I2C1_SCL"`, `"DS18B20_DQ"`, `"BT1"`, `"G_LED"`, `"Y_LED"`, `"R_LED"`, `"BT2"`.
- **Відмова від `gpio-leds` / `gpio-keys`:** лінії LED і кнопок свідомо не прив'язані до ядерних драйверів, щоб `libgpiod` v2 у userspace отримував ексклюзивний доступ без помилки `EBUSY`.

### Фрагмент ядра (`linux.fragment`)
Усі драйвери зібрано **вбудованими (`=y`)**, а не модулями (`=m`): `CONFIG_I2C_DESIGNWARE_CORE`, `CONFIG_I2C_DESIGNWARE_PLATFORM`, `CONFIG_I2C_CHARDEV`, `CONFIG_REGMAP_I2C`, `CONFIG_IIO`, `CONFIG_BMP280`, `CONFIG_BMP280_I2C`, `CONFIG_BH1750`, `CONFIG_W1`, `CONFIG_W1_MASTER_GPIO`, `CONFIG_W1_SLAVE_THERM`, `CONFIG_GPIO_CDEV`. Також застосовано `linux-4k-page-size.fragment` (4 КБ сторінки пам'яті замість 16 КБ для повної сумісності з glibc/userspace). Вбудовані драйвери гарантують наявність усіх пристроїв у `sysfs` ще до старту BusyBox `init`.

---

## 6. Архітектура userspace-демона та зберігання даних

Демон написаний на **C++17**, відформатований за `.clang-format`, компілюється з `-Wall -Wextra -Wpedantic` без попереджень і оформлений як пакет Buildroot (`BR2_PACKAGE_ENV_SENSOR_HUB`, `generic-package`, `SITE_METHOD = local`, залежність `libgpiod2`).

### Компоненти
- **`Config` (`config.cpp`):** розбір CLI-параметрів і строга валідація порогів (`temp_warn_low < temp_warn_high <= temp_crit_high`, `interval_ms >= 500`, захист від `NaN`/від'ємних значень).
- **`SysfsSensorReader` (`sensors.cpp`):** динамічно знаходить пристрої в `/sys/bus/iio/devices/iio:device*/name` (`bme280`/`bmp280`, `bh1750`) і `/sys/bus/w1/devices/28-*` (DS18B20), не прив'язуючись до порядку нумерації. Застосовує реальні масштаби ядра 6.12 (`in_temp_input / 1000`, `in_humidityrelative_input / 1000`, `in_pressure_input * 10` у гПа; `in_illuminance_raw * in_illuminance_scale` у люксах; `temperature / 1000` із fallback на парсинг `w1_slave` з перевіркою CRC). При помилці читання скидає кеш шляху і автоматично відновлюється після повернення датчика.
- **`LibgpiodController` (`gpio_controller.cpp`):** реалізація на **libgpiod v2** (`libgpiod.so.3`):
  - автоматично знаходить `/dev/gpiochip*`, що містить DT-імена ліній (`G_LED` тощо), із резервом на RP1-константи;
  - атомарно резервує 3 LED одним output-запитом (`gpiod_line_request_set_values_subset`);
  - атомарно резервує 2 кнопки (`active_low=true`, `GPIOD_LINE_BIAS_PULL_UP`, `GPIOD_LINE_EDGE_RISING`, апаратний/ядерний + програмний debounce 50 мс);
  - віддає дескриптор `gpiod_line_request_get_fd()` у `poll()`, а при `shutdown()` гарантовано гасить усі 3 LED.
- **`CsvLogger` (`csv_logger.cpp`):** створює батьківські каталоги, дописує заголовок лише один раз, форматує рядки (`timestamp_utc,uptime_s,trigger,bme280_temp_c,bme280_hum_pct,bme280_press_hpa,ds18b20_temp_c,bh1750_lux,status,errors`) і викликає `fflush()` + `fsync()` на кожному записі.
- **`HubService` (`hub_service.cpp`):** однопотоковий event-driven цикл на **`poll()`** по двох дескрипторах (`signalfd` для `SIGINT`/`SIGTERM` і `btn_fd` від `libgpiod`) з точними таймаутами по `CLOCK_MONOTONIC` (~0% CPU у простої, компенсація ~750 мс конверсії DS18B20 для чіткого 150 мс heartbeat-проблиску).

### Скінченний автомат індикації (FSM) і кнопки

| Стан | Поведінка світлофора | Умова |
|---|---|---|
| `NORMAL` | `G_LED` горить + 150 мс проблиск OFF при записі CSV | Усі 3 датчики справні, `18 <= T <= 28 C`, `lux >= 50` |
| `WARNING` | `Y_LED` горить постійно | `T < 18 C`, `T > 28 C` або `lux < 50` |
| `PAUSED` | `Y_LED` повільно блимає (1 Гц: 500 мс ON / 500 мс OFF) | Періодичний таймер призупинено кнопкою `BT1` |
| `CRITICAL` | `R_LED` горить постійно | `T > 35 C` або `|T_bme280 - T_ds18b20| > 5 C` |
| `ERROR` | `R_LED` швидко блимає (4 Гц: 125 мс ON / 125 мс OFF) | Збій будь-якого датчика (демон не падає, авто-відновлення) |

- **`BT1` (GPIO5, Pin 29):** перемикає `ACTIVE <-> PAUSED`; при виході з паузи одразу виконує замір `trigger=RESUME`.
- **`BT2` (GPIO27, Pin 13):** миттєво знімає ручний замір `trigger=BUTTON` (працює як в активному режимі, так і під час паузи).

### Розподіл сховища (`/var/lib` vs `/var/log`)
У Buildroot `/var/log` є символьним посиланням на `/tmp` (`tmpfs` у RAM). Тому:
- **Телеметрія CSV** записується на постійний розділ `ext4` у **`/var/lib/envhub/sensors.csv`** (з `fsync()`), що гарантує збереження даних після `reboot` або зникнення живлення.
- **Діагностичний лог демона** пишеться в **`/var/log/envhub.log`** (`tmpfs`), щоб не зношувати microSD зайвими службовими записами.

---

## 7. Верифікація та результати тестування

1. **Автоматизовані тести на хості (`make test`):** 7/7 тестів пройшли без попереджень (`test_board_pinout_constants`, `test_config_defaults_and_overrides`, `test_config_validation_errors`, `test_sysfs_sensor_reader_scaling_and_recovery`, `test_csv_logger_header_and_append`, `test_fsm_state_evaluation_and_leds`, `test_hub_service_buttons_and_recovery`).
2. **Верифікація на реальній Raspberry Pi 5 Rev 1.1 (усі етапи):**
   - Завантаження `SPI EEPROM -> U-Boot 2026.01 -> boot.scr -> Linux 6.12.61 -> BusyBox init` підтверджено по UART `/dev/ttyAMA0`.
   - `i2cdetect -y 1` показав `UU` на `0x23` (`bh1750`) і `0x76` (`bme280`, chip ID `0x60`); 1-Wire визначив `28-00000097c793`.
   - Живе тестування демона підтвердило стабільний період опитування, переходи `NORMAL <-> WARNING`, `BT1` (`PAUSED`/`RESUME`), `BT2` (`BUTTON` в активному режимі та на паузі), фізичне відключення й повернення DS18B20 (`ERROR -> NORMAL`), чистий вихід по `SIGINT`/`SIGTERM` із гасінням усіх LED, автозапуск через `/etc/init.d/S80envhub` та збереження CSV після `reboot`.
