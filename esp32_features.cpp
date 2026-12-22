/*
***************************************************************************
*
* Non-standard features for the esp32_sigrok Rigol emulation (ESP32-S31):
* logic analyzer display, sigrok protocol decoding and signal generator.
*
* This program is free software: you can redistribute it and/or modify
* it under the terms of the GNU General Public License as published by
* the Free Software Foundation, either version 3 of the License, or
* (at your option) any later version.
*
***************************************************************************
*/

#include "mainwindow.h"
#include "la_dialog.h"
#include "awg_dialog.h"


void UI_Mainwindow::toggle_la_display(bool on)
{
  devparms.la_display = on ? 1 : 0;

  if(!on)  devparms.labufsz = 0;

  waveForm->update();
}


void UI_Mainwindow::open_la_dialog()
{
  UI_la_dialog dialog(this);

  dialog.exec();

  waveForm->update();
}


void UI_Mainwindow::open_awg_dialog()
{
  if(!devparms.connected)
  {
    QMessageBox::information(this, "Signal generator", "Connect to a device first.");
    return;
  }

  if(devparms.awg_channel_cnt < 1)
  {
    QMessageBox::information(this, "Signal generator",
                             QString("The %1 has no signal generator.").arg(devparms.modelname));
    return;
  }

  UI_awg_dialog dialog(this);

  dialog.exec();
}


void UI_Mainwindow::save_esp32_settings()
{
  QSettings settings;

  settings.setValue("esp32/la_mask", devparms.la_display_mask);

  settings.remove("esp32_decoder_channels");
  settings.remove("esp32_decoder_options");

  if(!srd_decoder->enabled())
  {
    settings.remove("esp32/decoder");
    return;
  }

  settings.setValue("esp32/decoder", srd_decoder->decoder_id());

  QMap<QString, int> chans = srd_decoder->channel_map();
  settings.beginGroup("esp32_decoder_channels");
  for(auto it = chans.constBegin(); it != chans.constEnd(); ++it)  settings.setValue(it.key(), it.value());
  settings.endGroup();

  QMap<QString, QString> opts = srd_decoder->option_map();
  settings.beginGroup("esp32_decoder_options");
  for(auto it = opts.constBegin(); it != opts.constEnd(); ++it)  settings.setValue(it.key(), it.value());
  settings.endGroup();
}
