/*
 * Copyright (c) 2023 Mario Limonciello <superm1@gmail.com>
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU General Public License version 3 as published by
 * the Free Software Foundation.
 *
 */

#define G_LOG_DOMAIN "CpuDriver"

#include <errno.h>
#include <fcntl.h>
#include <glib/gstdio.h>

#include "ppd-utils.h"
#include "ppd-driver-cpu.h"

#define CPUFREQ_POLICY_DIR "/sys/devices/system/cpu/cpufreq/"
#define GOVERNOR_BALANCED "schedutil"
#define GOVERNOR_PERFORMANCE "performance"

/**
 * SECTION:ppd-driver-cpu
 * @Short_description: CPU Drivers
 * @Title: CPU Profile Drivers
 *
 * Profile drivers are the implementation of the different profiles for
 * the whole system. A driver will need to implement support for `power-saver`
 * and `balanced` at a minimum.
 *
 * CPU drivers are typically used to change specifically the CPU efficiency
 * to match the desired platform state.
 */

G_DEFINE_TYPE (PpdDriverCpu, ppd_driver_cpu, PPD_TYPE_DRIVER)

static void
ppd_driver_cpu_finalize (GObject *object)
{
  G_OBJECT_CLASS (ppd_driver_cpu_parent_class)->finalize (object);
}

static void
ppd_driver_cpu_class_init (PpdDriverCpuClass *klass)
{
  GObjectClass *object_class;

  object_class = G_OBJECT_CLASS (klass);
  object_class->finalize = ppd_driver_cpu_finalize;
}

static void
ppd_driver_cpu_init (PpdDriverCpu *self)
{
}

/**
 * ppd_driver_cpu_find_governors:
 *
 * Finds the scaling_governor file of every cpufreq policy, for drivers that
 * switch between the schedutil and performance governors.
 *
 * Returns: (transfer full) (nullable): the paths, or %NULL when there is no
 * policy, or when a policy does not offer both governors or cannot be
 * written: a policy left on its own governor would undo the profile there.
 */
GPtrArray *
ppd_driver_cpu_find_governors (void)
{
  g_autoptr(GDir) dir = NULL;
  g_autoptr(GPtrArray) governor_paths = NULL;
  g_autofree char *policy_dir = NULL;
  const char *dirname;

  policy_dir = ppd_utils_get_sysfs_path (CPUFREQ_POLICY_DIR);
  dir = g_dir_open (policy_dir, 0, NULL);
  if (!dir) {
    g_debug ("Could not open %s", policy_dir);
    return NULL;
  }

  governor_paths = g_ptr_array_new_with_free_func (g_free);
  while ((dirname = g_dir_read_name (dir)) != NULL) {
    g_autofree char *available_path = NULL;
    g_autofree char *governor_path = NULL;
    g_autofree char *contents = NULL;
    g_auto(GStrv) governors = NULL;
    g_autoptr(GError) error = NULL;
    int fd;

    if (!g_str_has_prefix (dirname, "policy"))
      continue;

    available_path = g_build_filename (policy_dir,
                                       dirname,
                                       "scaling_available_governors",
                                       NULL);
    if (!g_file_get_contents (available_path, &contents, NULL, &error)) {
      g_debug ("Failed to read %s: %s", available_path, error->message);
      return NULL;
    }

    governors = g_strsplit_set (g_strstrip (contents), " \t", -1);
    if (!g_strv_contains ((const char * const *) governors, GOVERNOR_BALANCED) ||
        !g_strv_contains ((const char * const *) governors, GOVERNOR_PERFORMANCE)) {
      g_debug ("%s offers governors '%s', without both %s and %s",
               dirname, contents, GOVERNOR_BALANCED, GOVERNOR_PERFORMANCE);
      return NULL;
    }

    governor_path = g_build_filename (policy_dir,
                                      dirname,
                                      "scaling_governor",
                                      NULL);
    fd = g_open (governor_path, O_WRONLY);
    if (fd == -1) {
      g_debug ("Could not open %s for writing: %s",
               governor_path, g_strerror (errno));
      return NULL;
    }
    g_close (fd, NULL);

    g_ptr_array_add (governor_paths, g_steal_pointer (&governor_path));
  }

  if (governor_paths->len == 0)
    return NULL;

  g_debug ("Switching the governor of %u cpufreq policies", governor_paths->len);
  return g_steal_pointer (&governor_paths);
}

/**
 * ppd_driver_cpu_profile_to_governor:
 * @profile: a #PpdProfile
 *
 * Returns: the cpufreq governor for @profile: performance for the
 * performance profile, schedutil for the others.
 */
const char *
ppd_driver_cpu_profile_to_governor (PpdProfile profile)
{
  switch (profile) {
  case PPD_PROFILE_POWER_SAVER:
  case PPD_PROFILE_BALANCED:
    return GOVERNOR_BALANCED;
  case PPD_PROFILE_PERFORMANCE:
    return GOVERNOR_PERFORMANCE;
  }

  g_return_val_if_reached (NULL);
}
