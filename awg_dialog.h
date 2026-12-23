/*
***************************************************************************
*
* Signal generator dialog for scopes with a built-in source ("-S" models,
* and the esp32_sigrok emulation which drives the ESP32-S31 DAC).
* Uses the :SOURce<n>:... commands of the DS1000Z-S / DS2000A-S series.
*
* This program is free software: you can redistribute it and/or modify
* it under the terms of the GNU General Public License as published by
* the Free Software Foundation, either version 3 of the License, or
* (at your option) any later version.
*
***************************************************************************
*/

#ifndef UI_AWG_DIALOG_H
#define UI_AWG_DIALOG_H

#include "qt_headers.h"

class UI_Mainwindow;

class UI_awg_dialog : public QDialog
{
  Q_OBJECT

public:
  UI_awg_dialog(UI_Mainwindow *parent);

private:
  UI_Mainwindow *mainwindow;

  QCheckBox      *output[2], *testBox;
  QComboBox      *func[2];
  QDoubleSpinBox *freq[2], *ampl[2], *offs[2];

private slots:
  void apply();
};

#endif
