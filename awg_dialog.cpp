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

  int chans = mainwindow->devparms.awg_channel_cnt;
  if(chans > 2)  chans = 2;

  for(int i=0; i<chans; i++)
  {
    QLabel *hdr = new QLabel(QString("Source %1").arg(i + 1));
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
    freq[i]->setRange(0.1, 25000000.0);
    freq[i]->setDecimals(1);
    freq[i]->setSuffix(" Hz");
    freq[i]->setValue(100.0);
    grid->addWidget(freq[i], 3, i + 1);

    ampl[i] = new QDoubleSpinBox;
    ampl[i]->setRange(0.0, 10.0);
    ampl[i]->setDecimals(3);
    ampl[i]->setSingleStep(0.1);
    ampl[i]->setSuffix(" Vpp");
    ampl[i]->setValue(2.0);
    grid->addWidget(ampl[i], 4, i + 1);

    offs[i] = new QDoubleSpinBox;
    offs[i]->setRange(-5.0, 5.0);
    offs[i]->setDecimals(3);
    offs[i]->setSingleStep(0.1);
    offs[i]->setSuffix(" V");
    offs[i]->setValue(1.65);
    grid->addWidget(offs[i], 5, i + 1);
  }

  QLabel *note = new QLabel("ESP32-S31: DAC output 0 - 3.3 V, up to a few kHz.\n"
                            "Source 1 on GPIO4 (left header pin 12), source 2 on GPIO5 (right header pin 12).");
  note->setWordWrap(true);

  QPushButton *applyButton = new QPushButton("Apply");
  QPushButton *closeButton = new QPushButton("Close");

  QHBoxLayout *buttons = new QHBoxLayout;
  buttons->addStretch(1);
  buttons->addWidget(applyButton);
  buttons->addWidget(closeButton);

  QVBoxLayout *vbox = new QVBoxLayout;
  vbox->addLayout(grid);
  vbox->addWidget(note);
  vbox->addLayout(buttons);
  setLayout(vbox);

  connect(applyButton, SIGNAL(clicked()), this, SLOT(apply()));
  connect(closeButton, SIGNAL(clicked()), this, SLOT(close()));

  for(int i=0; i<chans; i++)
  {
    connect(output[i], SIGNAL(toggled(bool)), this, SLOT(apply()));
  }
}


void UI_awg_dialog::apply()
{
  char str[128];

  if(!mainwindow->devparms.connected)  return;

  int chans = mainwindow->devparms.awg_channel_cnt;
  if(chans > 2)  chans = 2;

  for(int i=0; i<chans; i++)
  {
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
