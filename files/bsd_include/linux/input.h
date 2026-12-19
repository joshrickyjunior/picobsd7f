/* linux/input.h -- evdev input types and ioctls used by xmicro */
#ifndef _BSD_LINUX_INPUT_H
#define _BSD_LINUX_INPUT_H

#include <stdint.h>
#include <sys/time.h>
#include <sys/ioctl.h>

struct input_event {
    struct timeval time;
    uint16_t type;
    uint16_t code;
    int32_t value;
};

struct input_absinfo {
    int32_t value;
    int32_t minimum;
    int32_t maximum;
    int32_t fuzz;
    int32_t flat;
    int32_t resolution;
};

#define EV_SYN    0x00
#define EV_KEY    0x01
#define EV_REL    0x02
#define EV_ABS    0x03
#define EV_MAX    0x1f

#define SYN_REPORT 0

#define KEY_ENTER 28
#define KEY_A     30
#define KEY_MAX   0x2ff

#define REL_X      0x00
#define REL_Y      0x01
#define REL_HWHEEL 0x06
#define REL_WHEEL  0x08
#define REL_MAX    0x0f

#define ABS_X   0x00
#define ABS_Y   0x01
#define ABS_MAX 0x3f

#define BTN_LEFT    0x110
#define BTN_RIGHT   0x111
#define BTN_MIDDLE  0x112
#define BTN_SIDE    0x113
#define BTN_EXTRA   0x114
#define BTN_TOUCH   0x14a

#define EVIOCGBIT(ev, len) _IOC(_IOC_READ, 'E', 0x20 + (ev), len)
#define EVIOCGABS(abs)     _IOR('E', 0x40 + (abs), struct input_absinfo)

#endif
