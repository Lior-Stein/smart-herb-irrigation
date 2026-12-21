SMART_HERB_IRRIGATION_VERSION = local
SMART_HERB_IRRIGATION_SITE = $(BR2_EXTERNAL_SMART_IRRIGATION_PATH)/..
SMART_HERB_IRRIGATION_SITE_METHOD = local
SMART_HERB_IRRIGATION_DEPENDENCIES = i2c-tools libgpiod

define SMART_HERB_IRRIGATION_BUILD_CMDS
	$(TARGET_MAKE_ENV) $(MAKE) -C $(@D) \
		CC="$(TARGET_CC)" \
		CPPFLAGS="$(TARGET_CPPFLAGS)" \
		CFLAGS="$(TARGET_CFLAGS)" \
		LDFLAGS="$(TARGET_LDFLAGS)"
endef

define SMART_HERB_IRRIGATION_INSTALL_TARGET_CMDS
	$(INSTALL) -D -m 0755 $(@D)/irrigation $(TARGET_DIR)/usr/bin/irrigation
	$(INSTALL) -D -m 0644 $(@D)/irrigation.conf $(TARGET_DIR)/etc/irrigation.conf
	$(INSTALL) -d -m 0755 $(TARGET_DIR)/var/lib/irrigation
	$(INSTALL) -D -m 0644 $(BR2_EXTERNAL_SMART_IRRIGATION_PATH)/package/smart-herb-irrigation/irrigation.logrotate \
	$(TARGET_DIR)/etc/irrigation-logrotate.conf
	$(INSTALL) -d -m 0755 $(TARGET_DIR)/etc/cron/crontabs
	cron_file="$(TARGET_DIR)/etc/cron/crontabs/root"; \
	job='0 3 * * * /usr/sbin/logrotate -s /var/lib/irrigation/logrotate.status /etc/irrigation-logrotate.conf'; \
	touch "$$cron_file" && \
	{ grep -Fqx -- "$$job" "$$cron_file" || \
	  printf '\n%s\n' "$$job" >> "$$cron_file"; } && \
	chmod 0600 "$$cron_file"
endef

define SMART_HERB_IRRIGATION_INSTALL_INIT_SYSV
	$(INSTALL) -D -m 0755 $(@D)/S99irrigation $(TARGET_DIR)/etc/init.d/S99irrigation
endef

$(eval $(generic-package))