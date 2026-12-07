#pragma once
// Buttons (and the battery reading, which shares the power chip's I2C bus).
//   Big button (front)  click: pause / continue     hold: restart averaging
//   Side button         click: next screen          hold: previous screen
namespace input {
void start();
}
