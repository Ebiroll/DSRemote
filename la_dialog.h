/*
***************************************************************************
*
* Logic analyzer channels and sigrok protocol decoder setup.
* Non-standard feature for the esp32_sigrok Rigol emulation.
*
* This program is free software: you can redistribute it and/or modify
* it under the terms of the GNU General Public License as published by
* the Free Software Foundation, either version 3 of the License, or
* (at your option) any later version.
*
***************************************************************************
*/

#ifndef UI_LA_DIALOG_H
#define UI_LA_DIALOG_H

#include "qt_headers.h"
#include <QScrollArea>
#include <QLineEdit>
#include <QVector>
#include "sigrok_decoder.h"

class UI_Mainwindow;

class UI_la_dialog : public QDialog
{
  Q_OBJECT

public:
  UI_la_dialog(UI_Mainwindow *parent);

private:
  UI_Mainwindow *mainwindow;
  SigrokDecoder *decoder;
  QVector<sigrok_decoder_info> decoders;

  QCheckBox *chan[16];
  QComboBox *decoderBox;
  QLabel *descLabel;
  QScrollArea *scroll;
  QLineEdit *thresholdEdit;         // for CH1 and CH2 as input
  QVector<QComboBox *> chanBoxes;   // same order as the channels of the decoder
  QVector<QWidget *> optWidgets;    // QComboBox or QLineEdit, same order as the options

  void fill_decoder(int idx, bool use_saved);

private slots:
  void decoder_changed(int);
  void accept_clicked();
};

#endif
