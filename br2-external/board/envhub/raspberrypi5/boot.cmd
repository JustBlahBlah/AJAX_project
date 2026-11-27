# U-Boot boot script for Raspberry Pi 5 - Environmental Sensor Hub
echo "=== RPi5 Environmental Sensor Hub: U-Boot Boot Script ==="

echo "Loading Linux kernel (Image) from SD card..."
if load mmc 0:1 ${kernel_addr_r} Image; then
    setenv sd_dev 0
    echo "Kernel loaded from mmc 0:1 to ${kernel_addr_r}"
elif load mmc 1:1 ${kernel_addr_r} Image; then
    setenv sd_dev 1
    echo "Kernel loaded from mmc 1:1 to ${kernel_addr_r}"
else
    echo "ERROR: Failed to load Image from mmc 0:1 or mmc 1:1"
    exit 1
fi

if test -n "${fdt_addr}"; then
    echo "Using EEPROM-patched DTB at ${fdt_addr}"
    fdt addr ${fdt_addr}
    fdt get value dt_model / model
    echo "DTB model: ${dt_model}"
    # Preserve EEPROM-generated bootargs (numa=fake=8, pci=pcie_bus_safe, cmdline.txt)
    if fdt get value eeprom_bootargs /chosen bootargs; then
        setenv bootargs "${eeprom_bootargs}"
    else
        setenv bootargs "console=ttyAMA10,115200 console=ttyAMA0,115200 root=/dev/mmcblk0p2 rootfstype=ext4 rootwait"
    fi
    booti ${kernel_addr_r} - ${fdt_addr}
else
    echo "Firmware DTB not found; falling back to bcm2712d0-rpi-5-b-envhub.dtb from mmc ${sd_dev}:1..."
    setenv bootargs "console=ttyAMA10,115200 console=ttyAMA0,115200 root=/dev/mmcblk0p2 rootfstype=ext4 rootwait"
    load mmc ${sd_dev}:1 ${fdt_addr_r} bcm2712d0-rpi-5-b-envhub.dtb
    booti ${kernel_addr_r} - ${fdt_addr_r}
fi
