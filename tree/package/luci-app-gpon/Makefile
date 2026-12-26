# SPDX-License-Identifier: Apache-2.0

include $(TOPDIR)/rules.mk

LUCI_TITLE:=GPON ONU configuration (Lantiq/MA5671A)
LUCI_DESCRIPTION:=ONU identity/VLAN/interoperability, optical calibration and module status pages for \
	the Lantiq GPON ONU stack, from the vendor firmware, as a JavaScript LuCI app.
LUCI_DEPENDS:=+luci-base +gpon-stack-config +rpcd-mod-ucode +ucode-mod-fs +ucode-mod-uci +ucode-mod-math +ucode-mod-digest +ucode-mod-ubus +ucode-mod-uloop +uclient-fetch
LUCI_PKGARCH:=all

PKG_LICENSE:=Apache-2.0
PKG_LICENSE_FILES:=LICENSE
PKG_MAINTAINER:=Peter Pon <336728588+metal-stress@users.noreply.github.com>


# THE DOCUMENTS A BROWSER FETCHES FROM THE WEB SERVER, without a login: links under /www/luci-static/resources/gpon/, NAME=TARGET.
# Only what is the same on every module of a build may be linked here: nothing of this unit (a serial, a password, a setting, the
# model in use) and nothing of its owner. Why each one may:
#   profile_schema.json  the statements a profile document may carry, generated from the source at build time
#   me751.json           the attribute names, sizes and types of the module's ME classes: a table of the source
#   oem_tables           the class tables of every model the firmware ships, whichever is in use; the page names the one it wants
#   public               /tmp/luci-gpon-rpc-public, written by luci.gpon alone (its PUBLIC-DOC block): the option table as the shipped program
#                        prints it (names, forms, help texts, defaults; no stored value) and the shipped models (never an installed one)
# A browser keeps each for good under the pages' version, so the build's identifier covers what they hold: the omci-utils-ng
# package makes its second half from the same files (its Makefile, PETERPON_PAGES_ID). A link added here is added there.
GPON_PUBLIC_LINKS := \
	profile_schema.json=usr/share/omci-ng/profile_schema.json \
	me751.json=usr/share/omci-ng/assist/me751.json \
	oem_tables=usr/share/omci-ng/oem_tables \
	public=tmp/luci-gpon-rpc-public

# (run by luci.mk's Build/Prepare after it copied htdocs/ and root/; relative links, so they hold in a staged root too)
define Build/Prepare/luci-app-gpon
	$(INSTALL_DIR) $(PKG_BUILD_DIR)/htdocs/luci-static/resources/gpon
	$(foreach l,$(GPON_PUBLIC_LINKS),$(LN) ../../../../$(lastword $(subst =, ,$(l))) \
		$(PKG_BUILD_DIR)/htdocs/luci-static/resources/gpon/$(firstword $(subst =, ,$(l)));)
endef

# Absolute include: this package lives in package/, not inside the luci feed, so the
# feed-relative `include ../../luci.mk` used by in-feed apps cannot work here.
include $(TOPDIR)/feeds/luci/luci.mk


# call BuildPackage - OpenWrt buildroot signature
