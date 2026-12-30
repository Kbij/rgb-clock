/*
 * ConfigTests.h
 *
 *  Created on: Aug 16, 2017
 *      Author: koen
 */

#ifndef SRC_CONFIGTESTS_H_
#define SRC_CONFIGTESTS_H_

#include <string>

std::string CONFIG = R"({
  "hw_revision": 2,
  "rtc_addr": 104,
  "radio_addr": 99,
  "centralio_addr": 32,
  "clockunits": [
    {
      "name": "Unit1",
      "light_addr": 65,
      "backlight_addr": 64,
      "keyboard_addr": 90,
      "amplifier_addr": 108,
      "lcd_addr": 33,
      "lightsensor_addr": 41
    },
    {
      "name": "Unit2",
      "light_addr": 67,
      "backlight_addr": 66,
      "keyboard_addr": 91,
      "amplifier_addr": 109,
      "lcd_addr": 34,
      "lightsensor_addr": 57
    }
  ]
}
)";

#endif /* SRC_CONFIGTESTS_H_ */
