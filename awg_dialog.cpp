/*
***************************************************************************
*
* Signal generator dialog, see awg_dialog.h
*
* This program is free software: you can redistribute it and/or modify
* it under the terms of the GNU General Public License as published by
* the Free Software Foundation, either version 3 of the License, or
* (at your option) any later version.
*
***************************************************************************
*/

#include "awg_dialog.h"
#include "mainwindow.h"


static const char *func_cmd[] = { "SIN", "SQU", "RAMP", "DC" };


UI_awg_dialog::UI_awg_dialog(UI_Mainwindow *parent) : QDialog(parent)
{
  mainwindow = parent;

  setWindowTitle("Signal generator");

  QGridLayout *grid = new QGridLayout;

  grid->addWidget(new QLabel("Output"), 1, 0);
  grid->addWidget(new QLabel("Function"), 2, 0);
  grid->addWidget(new QLabel("Frequency"), 3, 0);
  grid->addWidget(new QLabel("Amplitude"), 4, 0);
  grid->addWidget(new QLabel("Offset"), 5, 0);

  struct device_settings &dp = mainwindow->devparms;

  int chans = dp.awg_channel_cnt;
  if(chans > 2)  chans = 2;

  for(int i=0; i<chans; i++)
  {
    QString title = QString("Source %1").arg(i + 1);
    if(dp.sys_pins_known)  title += QString("\n%1 (DAC%2)").arg(dp.gen_pin_name[i]).arg(i + 1);
    QLabel *hdr = new QLabel(title);
    hdr->setAlignment(Qt::AlignCenter);
    grid->addWidget(hdr, 0, i + 1);

    output[i] = new QCheckBox("On");
    grid->addWidget(output[i], 1, i + 1);

    func[i] = new QComboBox;
    func[i]->addItem("Sine");
    func[i]->addItem("Square");
    func[i]->addItem("Ramp");
    func[i]->addItem("DC");
    grid->addWidget(func[i], 2, i + 1);

    freq[i] = new QDoubleSpinBox;
    freq[i]->setRange(0.1, dp.is_esp32 ? 5000.0 : 25000000.0);
    freq[i]->setDecimals(1);
    freq[i]->setSuffix(" Hz");
    freq[i]->setValue(100.0);
    grid->addWidget(freq[i], 3, i + 1);

    ampl[i] = new QDoubleSpinBox;
    ampl[i]->setRange(0.0, dp.is_esp32 ? 3.3 : 10.0);
    ampl[i]->setDecimals(3);
    ampl[i]->setSingleStep(0.1);
    ampl[i]->setSuffix(" Vpp");
    ampl[i]->setValue(2.0);
    grid->addWidget(ampl[i], 4, i + 1);

    offs[i] = new QDoubleSpinBox;
    offs[i]->setRange(dp.is_esp32 ? 0.0 : -5.0, dp.is_esp32 ? 3.3 : 5.0);
    offs[i]->setDecimals(3);
    offs[i]->setSingleStep(0.1);
    offs[i]->setSuffix(" V");
    offs[i]->setValue(1.65);
    grid->addWidget(offs[i], 5, i + 1);

    if(dp.awg[i].valid)
    {
      output[i]->setChecked(dp.awg[i].on);
      func[i]->setCurrentIndex(dp.awg[i].func);
      freq[i]->setValue(dp.awg[i].freq);
      ampl[i]->setValue(dp.awg[i].ampl);
      offs[i]->setValue(dp.awg[i].offs);
    }
  }

  testBox = NULL;

  QString text;
  if(dp.sys_pins_known)
  {
    text = QString("Output 0 - 3.3 V, up to 5 kHz. To see it, connect %1 (DAC1) to %2 (CH1).")
           .arg(dp.gen_pin_name[0], dp.ch_pin_name[0]);

    for(int i=0; i<chans; i++)
    {
      for(int d=0; d<16; d++)
      {
        if(!strcmp(dp.gen_pin_name[i], dp.la_pin_name[d]))
        {
          text += QString("\n%1 is also logic input D%2: remove what is connected to it before you switch on source %3.")
                  .arg(dp.gen_pin_name[i]).arg(d).arg(i + 1);
        }
      }
    }

    QStringList pins;
    for(int i=0; i<2; i++)
    {
      if(dp.test_pin_name[i][0])  pins << dp.test_pin_name[i];
    }
    if(!pins.isEmpty())
    {
      testBox = new QCheckBox(QString("Turn off the test signals (%1) while a source is on").arg(pins.join(", ")));
      testBox->setChecked(!dp.awg_keep_test);
    }
  }
  else if(dp.is_esp32)
    {
      text = "This firmware doesn't report the pins of the generator, and may not have one. Update the firmware.";
    }

  QLabel *note = new QLabel(text);
  note->setWordWrap(true);

  QPushButton *applyButton = new QPushButton("Apply");
  QPushButton *closeButton = new QPushButton("Close");

  QHBoxLayout *buttons = new QHBoxLayout;
  buttons->addStretch(1);
  buttons->addWidget(applyButton);
  buttons->addWidget(closeButton);

  QVBoxLayout *vbox = new QVBoxLayout;
  vbox->addLayout(grid);
  if(testBox)  vbox->addWidget(testBox);
  vbox->addWidget(note);
  vbox->addLayout(buttons);
  setLayout(vbox);

  connect(applyButton, SIGNAL(clicked()), this, SLOT(apply()));
  connect(closeButton, SIGNAL(clicked()), this, SLOT(close()));

  for(int i=0; i<chans; i++)
  {
    connect(output[i], SIGNAL(toggled(bool)), this, SLOT(apply()));
  }
  if(testBox)  connect(testBox, SIGNAL(toggled(bool)), this, SLOT(apply()));
}


void UI_awg_dialog::apply()
{
  char str[128];

  if(!mainwindow->devparms.connected)  return;

  int chans = mainwindow->devparms.awg_channel_cnt;
  if(chans > 2)  chans = 2;

  struct device_settings &dp = mainwindow->devparms;

  if(testBox)
  {
    // before the source is switched on, and also back on when no source is used
    bool any = false;
    for(int i=0; i<chans; i++)  any |= output[i]->isChecked();
    dp.awg_keep_test = !testBox->isChecked();
    mainwindow->set_cue_cmd((any && testBox->isChecked()) ? ":TEST:OUTP OFF" : ":TEST:OUTP ON");
  }

  for(int i=0; i<chans; i++)
  {
    dp.awg[i].valid = 1;
    dp.awg[i].on = output[i]->isChecked();
    dp.awg[i].func = func[i]->currentIndex();
    dp.awg[i].freq = freq[i]->value();
    dp.awg[i].ampl = ampl[i]->value();
    dp.awg[i].offs = offs[i]->value();

    snprintf(str, 128, ":SOUR%i:FUNC %s", i + 1, func_cmd[func[i]->currentIndex()]);
    mainwindow->set_cue_cmd(str);
    snprintf(str, 128, ":SOUR%i:FREQ %e", i + 1, freq[i]->value());
    mainwindow->set_cue_cmd(str);
    snprintf(str, 128, ":SOUR%i:VOLT %e", i + 1, ampl[i]->value());
    mainwindow->set_cue_cmd(str);
    snprintf(str, 128, ":SOUR%i:VOLT:OFFS %e", i + 1, offs[i]->value());
    mainwindow->set_cue_cmd(str);
    snprintf(str, 128, ":SOUR%i:OUTP %s", i + 1, output[i]->isChecked() ? "ON" : "OFF");
    mainwindow->set_cue_cmd(str);
  }
}
