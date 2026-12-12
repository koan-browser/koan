#!/bin/sh
# /app/bin/koan: starts Koan through cobalt (org.chromium.Chromium.BaseApp),
# which reads /app/etc/cobalt.ini, adds the flags from
# ~/.var/app/dev.koan.Koan/config/koan-flags.conf and runs zypak.

# Chromium's own relaunch (chrome://restart, Settings' Relaunch) re-runs this
# script in a new sandbox: cobalt sets ZYPAK_SPAWN_LATEST_ON_REEXEC and
# CHROME_WRAPPER (cobalt.ini's WrapperScript), so zypak turns the browser's
# re-exec into the Flatpak portal's Spawn of /app/bin/koan. Flatpak 1.18's
# portal gives that sandbox the host environment `flatpak run` was started
# with (the instance's run-environ), applied after Flatpak's own values, so
# PATH had no /app/bin and Koan quit with "cobalt: not found" (#694). A PATH
# without /app/bin only happens then: put back what `flatpak run` sets
# (default_exports in Flatpak's common/flatpak-run.c; XDG_DATA_DIRS as the
# 25.08 runtime has it) and drop what it never lets in from the host, and
# the DBUS_STARTER_* and GIO_USE_VFS of the portal service itself. The
# runtime's own GST_PLUGIN_SYSTEM_PATH and __EGL_EXTERNAL_PLATFORM_CONFIG_DIRS
# arrive intact, so they stay.
case ":${PATH:-}:" in
  *:/app/bin:*) ;;
  *)
    export PATH=/app/bin:/usr/bin
    export SHELL=/bin/sh
    export XDG_CONFIG_DIRS=/app/etc/xdg:/etc/xdg
    export XDG_DATA_DIRS=/app/share:/usr/share:/usr/share/runtime/share:/run/host/user-share:/run/host/share
    XDG_RUNTIME_DIR=/run/user/$(id -u)
    export XDG_RUNTIME_DIR
    unset LD_LIBRARY_PATH LD_PRELOAD LD_AUDIT TEMP TEMPDIR TMP TMPDIR TZDIR \
      PYTHONPATH PYTHONPYCACHEPREFIX PERLLIB PERL5LIB XCURSOR_PATH \
      GST_PLUGIN_PATH_1_0 GST_REGISTRY GST_REGISTRY_1_0 GST_PLUGIN_PATH \
      GST_PLUGIN_SCANNER GST_PLUGIN_SCANNER_1_0 \
      GST_PLUGIN_SYSTEM_PATH_1_0 GST_PRESET_PATH GST_PTP_HELPER \
      GST_PTP_HELPER_1_0 GST_INSTALL_PLUGINS_HELPER KRB5CCNAME \
      XKB_CONFIG_ROOT GIO_EXTRA_MODULES GDK_BACKEND VK_ADD_DRIVER_FILES \
      VK_ADD_LAYER_PATH VK_DRIVER_FILES VK_ICD_FILENAMES VK_LAYER_PATH \
      __EGL_EXTERNAL_PLATFORM_CONFIG_FILENAMES __EGL_VENDOR_LIBRARY_DIRS \
      __EGL_VENDOR_LIBRARY_FILENAMES \
      DBUS_STARTER_ADDRESS DBUS_STARTER_BUS_TYPE GIO_USE_VFS
    ;;
esac

exec cobalt "$@"
