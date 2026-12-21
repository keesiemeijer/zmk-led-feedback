#include <zephyr/device.h>
#include <zephyr/drivers/led_strip.h>
#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>

static int update_rgb(const struct device *dev, struct led_rgb *pixels, size_t count) {
    printk("PROBE_STRIP %lld %u %u %u %u\n", k_uptime_get(), pixels[0].r, pixels[0].g,
           pixels[0].b, count > 1 ? pixels[1].g : 0);
    return 0;
}

static const struct led_strip_driver_api api = {.update_rgb = update_rgb};

static int init(const struct device *dev) { return 0; }

DEVICE_DT_DEFINE(DT_NODELABEL(lf_test_strip), init, NULL, NULL, NULL, POST_KERNEL,
                 CONFIG_KERNEL_INIT_PRIORITY_DEVICE, &api);
