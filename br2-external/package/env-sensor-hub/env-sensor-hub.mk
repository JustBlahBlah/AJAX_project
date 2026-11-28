################################################################################
#
# env-sensor-hub
#
################################################################################

ENV_SENSOR_HUB_VERSION = 1.0.0
ENV_SENSOR_HUB_SITE = $(BR2_EXTERNAL_ENVHUB_PATH)/package/env-sensor-hub/src
ENV_SENSOR_HUB_SITE_METHOD = local
ENV_SENSOR_HUB_LICENSE = MIT
ENV_SENSOR_HUB_LICENSE_FILES = LICENSE
ENV_SENSOR_HUB_DEPENDENCIES = libgpiod2 host-pkgconf

define ENV_SENSOR_HUB_BUILD_CMDS
	$(TARGET_MAKE_ENV) $(MAKE) -C $(@D) \
		CXX="$(TARGET_CXX)" \
		CXXFLAGS="$(TARGET_CXXFLAGS)" \
		LDFLAGS="$(TARGET_LDFLAGS)" \
		PKG_CONFIG="$(PKG_CONFIG_HOST_BINARY)" \
		env-sensor-hub
endef

define ENV_SENSOR_HUB_INSTALL_TARGET_CMDS
	$(INSTALL) -D -m 0755 $(@D)/env-sensor-hub \
		$(TARGET_DIR)/usr/bin/env-sensor-hub
endef

$(eval $(generic-package))

