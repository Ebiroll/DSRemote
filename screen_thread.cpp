/*
***************************************************************************
*
* Author: Teunis van Beelen
*
* Copyright (C) 2015 - 2025 Teunis van Beelen
*
* Email: teuniz@protonmail.com
*
***************************************************************************
*
* This program is free software: you can redistribute it and/or modify
* it under the terms of the GNU General Public License as published by
* the Free Software Foundation, either version 3 of the License, or
* (at your option) any later version.
*
* This program is distributed in the hope that it will be useful,
* but WITHOUT ANY WARRANTY; without even the implied warranty of
* MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
* GNU General Public License for more details.
*
* You should have received a copy of the GNU General Public License
* along with this program.  If not, see <http://www.gnu.org/licenses/>.
*
***************************************************************************
*/


#include "screen_thread.h"


#define SPECT_LOG_MINIMUM (0.00000001)
#define SPECT_LOG_MINIMUM_LOG (-80)


void screen_thread::set_device(struct tmcdev *tmdev)
{
  params.cmd_cue_idx_in = 0;
  params.cmd_cue_idx_out = 0;
  params.connected = 0;
  params.frame_mask = 0;

  invalidate_timing();

  device = tmdev;
}


/* call this when the timebase of the device was changed without using the command cue */
void screen_thread::invalidate_timing()
{
  params.tb_valid = 0;
  params.held = 0;
  params.hold_wait = 0;
  params.wave_interval = 0;
}


/* esp32_sigrok sends the samples as they were captured, also when the timebase or the
 * offset was changed after the acquisition was stopped. Find out what the time between
 * two samples is and, when stopped, keep the timing of the capture.
 * returns 0 on success
 */
int screen_thread::update_timing(double xorigin, int samples)
{
  double nominal, interval, pre;

  if(!params.tb_valid)
  {
    if(tmc_write(":TIM:SCAL?") != 10)  return -1;
    if(tmc_read() < 1)  return -1;
    params.tb_scale = atof(device->buf);

    if(tmc_write(":TIM:OFFS?") != 10)  return -1;
    if(tmc_read() < 1)  return -1;
    params.tb_offset = atof(device->buf);

    params.tb_valid = 1;
  }

  if(params.triggerstatus != 5)  params.held = 0;

  if(!params.held)
  {
    nominal = params.tb_scale / 100.0;

    /* the middle sample is at the offset */
    interval = (params.tb_offset - xorigin) / (samples / 2);

    pre = (interval > 0) ? (-xorigin / interval) : 0;  /* samples before the trigger */

    if((pre < 0.5) || (pre > (samples - 1.5)) ||      /* trigger is outside the capture */
       (fabs(interval - nominal) < (nominal * 0.01)))
    {
      interval = nominal;
    }

    params.wave_interval = interval;
    params.held_xorigin = xorigin;

    if(params.hold_wait > 0)
    {
      params.hold_wait--;
    }
    else if(params.triggerstatus == 5)
      {
        params.held = 1;
      }
  }

  for(int i=0; i<MAX_CHNS; i++)  params.xorigin[i] = params.held_xorigin;

  params.la_xorigin = params.held_xorigin;

  return 0;
}


/* esp32_sigrok: get the status, the timing and the samples with one query. All samples
 * are from the same capture. Nothing is sent again when there is no new capture.
 * returns 0 on success
 */
int screen_thread::read_frame()
{
  struct __attribute__((packed)) {
    char magic[4];
    unsigned int seq;
    unsigned char state, sweep, mask, reserved;
    unsigned int samples;
    float xorigin, interval, rate, nominal;
    unsigned int depth;
    float counter;
  } hdr;

  char str[128];

  int mask = (params.chandisplay[0] ? 1 : 0) | (params.chandisplay[1] ? 2 : 0) | (params.la_display ? 4 : 0);

  params.frame_chan[0] = params.frame_chan[1] = params.frame_logic = NULL;

  if(mask && (mask == params.frame_mask))
  {
    snprintf(str, 128, ":WAV:FRAM? %i,%u", mask, params.frame_seq);
  }
  else
  {
    snprintf(str, 128, ":WAV:FRAM? %i", mask);
  }

  if(tmc_write(str) != (int)strlen(str))
  {
    params.error_line = __LINE__;
    return -1;
  }

  int n = tmc_read();

  if((n < (int)sizeof(hdr)) || memcmp(device->buf, "EFR1", 4))
  {
    params.error_line = __LINE__;
    return -1;
  }

  memcpy(&hdr, device->buf, sizeof(hdr));

  size_t need = sizeof(hdr);
  if(hdr.mask & 1)  need += hdr.samples;
  if(hdr.mask & 2)  need += hdr.samples;
  if(hdr.mask & 4)  need += hdr.samples * 2;

  if((hdr.samples > (WAVFRM_MAX_BUFSZ / 2)) || ((size_t)n < need))
  {
    params.error_line = __LINE__;
    return -1;
  }

  params.triggerstatus = hdr.state;
  params.triggersweep = hdr.sweep;
  params.samplerate = hdr.nominal;
  params.memdepth = hdr.depth;
  params.counterfreq = hdr.counter;
  params.debug_str[0] = 0;

  if(!hdr.mask)  return 0;

  const unsigned char *p = (const unsigned char *)device->buf + sizeof(hdr);
  for(int i=0; i<2; i++)
  {
    if(!(hdr.mask & (1 << i)))  continue;
    params.frame_chan[i] = p;
    p += hdr.samples;
  }
  if(hdr.mask & 4)  params.frame_logic = p;

  params.frame_seq = hdr.seq;
  params.frame_mask = mask;
  params.frame_samples = hdr.samples;
  params.real_samplerate = hdr.rate;
  params.wave_interval = hdr.interval;
  for(int i=0; i<MAX_CHNS; i++)  params.xorigin[i] = hdr.xorigin;
  params.la_xorigin = hdr.xorigin;

  return 0;
}


screen_thread::screen_thread()
{
  int i;

  device = NULL;

  h_busy = 0;

  for(i=0; i<MAX_CHNS; i++)
  {
    params.wavebuf[i] = (short *)malloc(WAVFRM_MAX_BUFSZ);
  }

  params.labuf = (unsigned short *)malloc(WAVFRM_MAX_BUFSZ);
  params.labufsz = 0;
  params.la_display = 0;
  params.la_xorigin = 0;
  params.is_esp32 = 0;
  params.has_frames = 0;
  params.frame_seq = 0;
  params.frame_mask = 0;
  params.frame_samples = 0;
  params.real_samplerate = 0;

  params.cmd_cue_idx_in = 0;
  params.cmd_cue_idx_out = 0;
  params.connected = 0;
}


screen_thread::~screen_thread()
{
  int i;

  for(i=0; i<MAX_CHNS; i++)
  {
    free(params.wavebuf[i]);
  }

  free(params.labuf);
}


void screen_thread::set_params(struct device_settings *dev_parms)
{
  deviceparms = dev_parms;
  params.connected = deviceparms->connected;
  params.modelserie = deviceparms->modelserie;
  params.chandisplay[0] = deviceparms->chandisplay[0];
  params.chandisplay[1] = deviceparms->chandisplay[1];
  params.chandisplay[2] = deviceparms->chandisplay[2];
  params.chandisplay[3] = deviceparms->chandisplay[3];
  params.chanscale[0] = deviceparms->chanscale[0];
  params.chanscale[1] = deviceparms->chanscale[1];
  params.chanscale[2] = deviceparms->chanscale[2];
  params.chanscale[3] = deviceparms->chanscale[3];
  params.la_display = deviceparms->la_display;
  params.countersrc = deviceparms->countersrc;
  params.cmd_cue_idx_in = deviceparms->cmd_cue_idx_in;
  params.math_fft_src = deviceparms->math_fft_src;
  params.math_fft = deviceparms->math_fft;
  params.math_fft_unit = deviceparms->math_fft_unit;
  params.fftbuf_in = deviceparms->fftbuf_in;
  params.fftbuf_out = deviceparms->fftbuf_out;
  params.fftbufsz = deviceparms->fftbufsz;
  params.k_cfg = deviceparms->k_cfg;
  params.kiss_fftbuf = deviceparms->kiss_fftbuf;
  params.current_screen_sf = deviceparms->current_screen_sf;
  params.is_esp32 = deviceparms->is_esp32;
  params.has_frames = deviceparms->is_esp32 && deviceparms->has_frames;
  if((params.math_fft != deviceparms->math_fft) || (params.math_fft_src != deviceparms->math_fft_src) ||
     (params.math_fft_unit != deviceparms->math_fft_unit))
  {
    params.frame_mask = 0;  /* the FFT must be calculated again, also when stopped */
  }
  params.debug_str[0] = 0;
  params.func_wrec_enable = deviceparms->func_wrec_enable;
  params.func_wrec_operate = deviceparms->func_wrec_operate;
  params.func_wplay_operate = deviceparms->func_wplay_operate;
  params.func_wplay_fcur = deviceparms->func_wplay_fcur;
  params.func_wrec_fmax = deviceparms->func_wrec_fmax;
  params.func_wrep_fmax = deviceparms->func_wplay_fmax;
}


void screen_thread::get_params(struct device_settings *dev_parms)
{
  int i;

  dev_parms->connected = params.connected;
  dev_parms->triggerstatus = params.triggerstatus;
  dev_parms->triggersweep = params.triggersweep;
  dev_parms->samplerate = params.samplerate;
  dev_parms->acquirememdepth = params.memdepth;
  dev_parms->counterfreq = params.counterfreq;
  dev_parms->wavebufsz = params.wavebufsz;
  dev_parms->labufsz = params.la_display ? params.labufsz : 0;
  dev_parms->la_xorigin = params.la_xorigin;
  dev_parms->wave_interval = params.wave_interval;
  dev_parms->real_samplerate = params.has_frames ? params.real_samplerate : 0;
  if(dev_parms->labufsz > 0)
  {
    memcpy(dev_parms->labuf, params.labuf, params.labufsz * sizeof(unsigned short));
  }
  for(i=0; i<MAX_CHNS; i++)
  {
    if(params.chandisplay[i])
    {
      memcpy(dev_parms->wavebuf[i], params.wavebuf[i], params.wavebufsz * sizeof(short));
      dev_parms->xorigin[i] = params.xorigin[i];
    }
  }
  dev_parms->thread_error_stat = params.error_stat;
  dev_parms->thread_error_line = params.error_line;
  dev_parms->cmd_cue_idx_out = params.cmd_cue_idx_out;
  dev_parms->thread_result = params.result;
  dev_parms->thread_job = params.job;
  if(dev_parms->thread_job == TMC_THRD_JOB_TRIGEDGELEV)
  {
    dev_parms->thread_value = params.triggeredgelevel;
  }
  if(dev_parms->thread_job == TMC_THRD_JOB_TIMDELAY)
  {
    dev_parms->timebasedelayoffset = params.timebasedelayoffset;
    dev_parms->timebasedelayscale = params.timebasedelayscale;
  }
  if(dev_parms->thread_job == TMC_THRD_JOB_FFTHZDIV)
  {
    dev_parms->math_fft_hscale = params.math_fft_hscale;
    dev_parms->math_fft_hcenter = params.math_fft_hcenter;
  }
  if(dev_parms->func_wrec_enable)
  {
    dev_parms->func_wrec_operate = params.func_wrec_operate;
    dev_parms->func_wplay_operate = params.func_wplay_operate;
    deviceparms->func_wplay_fcur = params.func_wplay_fcur;
    deviceparms->func_wrec_fmax = params.func_wrec_fmax;
    deviceparms->func_wplay_fmax = params.func_wrep_fmax;
  }
  if(params.debug_str[0])
  {
    params.debug_str[1023] = 0;

    printf("params.debug_str: ->%s<-\n", params.debug_str);
  }
}


int screen_thread::get_devicestatus()
{
  int line;

  usleep(TMC_GDS_DELAY);

  if(tmc_write(":TRIG:STAT?") != 11)
  {
    line = __LINE__;
    goto OUT_ERROR;
  }

  if(tmc_read() < 1)
  {
    line = __LINE__;
    goto OUT_ERROR;
  }

  if(!strcmp(device->buf, "TD"))
  {
    params.triggerstatus = 0;
  }
  else if(!strcmp(device->buf, "WAIT"))
    {
      params.triggerstatus = 1;
    }
    else if(!strcmp(device->buf, "RUN"))
      {
        params.triggerstatus = 2;
      }
      else if(!strcmp(device->buf, "AUTO"))
        {
          params.triggerstatus = 3;
        }
        else if(!strcmp(device->buf, "FIN"))
          {
            params.triggerstatus = 4;
          }
          else if(!strcmp(device->buf, "STOP"))
            {
              params.triggerstatus = 5;
            }
            else
            {
              line = __LINE__;
              goto OUT_ERROR;
            }

  usleep(TMC_GDS_DELAY);

  if(tmc_write(":TRIG:SWE?") != 10)
  {
    line = __LINE__;
    goto OUT_ERROR;
  }

  if(tmc_read() < 1)
  {
    line = __LINE__;
    goto OUT_ERROR;
  }

  if(!strcmp(device->buf, "AUTO"))
  {
    params.triggersweep = 0;
  }
  else if(!strcmp(device->buf, "NORM"))
    {
      params.triggersweep = 1;
    }
    else if(!strcmp(device->buf, "SING"))
      {
        params.triggersweep = 2;
      }
      else
      {
        line = __LINE__;
        goto OUT_ERROR;
      }

  usleep(TMC_GDS_DELAY);

  if(tmc_write(":ACQ:SRAT?") != 10)
  {
    line = __LINE__;
    goto OUT_ERROR;
  }

  if(tmc_read() < 1)
  {
    line = __LINE__;
    goto OUT_ERROR;
  }

  params.samplerate = atof(device->buf);

  usleep(TMC_GDS_DELAY);

  if(tmc_write(":ACQ:MDEP?") != 10)
  {
    line = __LINE__;
    goto OUT_ERROR;
  }

  if(tmc_read() < 1)
  {
    line = __LINE__;
    goto OUT_ERROR;
  }

  params.memdepth = atoi(device->buf);

  if(params.countersrc)
  {
    usleep(TMC_GDS_DELAY);

    if(tmc_write(":MEAS:COUN:VAL?") != 15)
    {
      line = __LINE__;
      goto OUT_ERROR;
    }

    if(tmc_read() < 1)
    {
      line = __LINE__;
      goto OUT_ERROR;
    }

    params.counterfreq = atof(device->buf);
  }

  if(params.func_wrec_enable)
  {
    usleep(TMC_GDS_DELAY);

    if(tmc_write(":FUNC:WREC:OPER?") != 16)
    {
      line = __LINE__;
      goto OUT_ERROR;
    }

    if(tmc_read() < 1)
    {
      line = __LINE__;
      goto OUT_ERROR;
    }

    if(params.modelserie == 6)
    {
      if(!strcmp(device->buf, "REC"))
      {
        params.func_wrec_operate = 1;
      }
      else if(!strcmp(device->buf, "STOP"))
        {
          params.func_wrec_operate = 0;
        }
        else
        {
          line = __LINE__;
          goto OUT_ERROR;
        }
    }
    else
    {
      if(!strcmp(device->buf, "RUN"))
      {
        params.func_wrec_operate = 1;
      }
      else if(!strcmp(device->buf, "STOP"))
        {
          params.func_wrec_operate = 0;
        }
        else
        {
          line = __LINE__;
          goto OUT_ERROR;
        }
    }

    usleep(TMC_GDS_DELAY);

    if(tmc_write(":FUNC:WREP:OPER?") != 16)
    {
      line = __LINE__;
      goto OUT_ERROR;
    }

    if(tmc_read() < 1)
    {
      line = __LINE__;
      goto OUT_ERROR;
    }

    if(!strcmp(device->buf, "PLAY"))
    {
      params.func_wplay_operate = 1;
    }
    else if(!strcmp(device->buf, "STOP"))
      {
        params.func_wplay_operate = 0;
      }
      else if(!strcmp(device->buf, "PAUS"))
        {
          params.func_wplay_operate = 2;
        }
        else
        {
          line = __LINE__;
          goto OUT_ERROR;
        }

    usleep(TMC_GDS_DELAY);

    if(tmc_write(":FUNC:WREP:FCUR?") != 16)
    {
      line = __LINE__;
      goto OUT_ERROR;
    }

    if(tmc_read() < 1)
    {
      line = __LINE__;
      goto OUT_ERROR;
    }

    params.func_wplay_fcur = atoi(device->buf);

    usleep(TMC_GDS_DELAY);

    if(tmc_write(":FUNC:WREC:FMAX?") != 16)
    {
      line = __LINE__;
      goto OUT_ERROR;
    }

    if(tmc_read() < 1)
    {
      line = __LINE__;
      goto OUT_ERROR;
    }

    params.func_wrec_fmax = atoi(device->buf);

    usleep(TMC_GDS_DELAY);

    if(tmc_write(":FUNC:WREP:FMAX?") != 16)
    {
      line = __LINE__;
      goto OUT_ERROR;
    }

    if(tmc_read() < 1)
    {
      line = __LINE__;
      goto OUT_ERROR;
    }

    params.func_wrep_fmax = atoi(device->buf);
  }

  params.debug_str[0] = 0;

  return 0;

OUT_ERROR:

  strlcpy(params.debug_str, device->hdrbuf, 1024);

  params.error_line = line;

  return -1;
}


void screen_thread::run()
{
  int i, j, k, n=0, chns=0, line, cmd_sent=0;

  char str[512];

  double y_incr, binsz;

  params.error_stat = 0;

  params.result = TMC_THRD_RESULT_NONE;

  params.job = TMC_THRD_JOB_NONE;

  params.wavebufsz = 0;

  if(device == NULL)
  {
    return;
  }

  if(h_busy)
  {
    return;
  }

  if(!params.connected)
  {
    h_busy = 0;

    return;
  }

  h_busy = 1;

  while(params.cmd_cue_idx_out != params.cmd_cue_idx_in)
  {
    if(params.is_esp32)
    {
      const char *cmd = deviceparms->cmd_cue[params.cmd_cue_idx_out];

      if((!strncmp(cmd, ":TIM:SCAL ", 10)) || (!strncmp(cmd, ":TIM:OFFS ", 10)))
      {
        params.tb_valid = 0;

        /* skip it when a newer value is waiting (mousewheel) */
        for(i=(params.cmd_cue_idx_out + 1) % TMC_CMD_CUE_SZ; i!=params.cmd_cue_idx_in; i=(i + 1) % TMC_CMD_CUE_SZ)
        {
          if(!strncmp(cmd, deviceparms->cmd_cue[i], 10))  break;
        }

        if(i != params.cmd_cue_idx_in)
        {
          params.cmd_cue_idx_out++;

          params.cmd_cue_idx_out %= TMC_CMD_CUE_SZ;

          continue;
        }
      }

      if((!strncmp(cmd, ":RUN", 4)) || (!strncmp(cmd, ":SING", 5)) || (!strncmp(cmd, ":TFOR", 5)))
      {
        params.held = 0;

        params.hold_wait = 5;  /* a new capture is coming */
      }
    }

    usleep(TMC_GDS_DELAY);

    if(!params.is_esp32 || strncmp(deviceparms->cmd_cue[params.cmd_cue_idx_out], ":MATH:", 6))
    {
      if(params.is_esp32 && (deviceparms->cmd_cue_resp[params.cmd_cue_idx_out] != NULL))
      {
        /* It sends nothing for a query it doesn't know, with *OPC? there is always a reply. */
        snprintf(str, 512, "%s;*OPC?", deviceparms->cmd_cue[params.cmd_cue_idx_out]);

        tmc_write(str);
      }
      else
      {
        tmc_write(deviceparms->cmd_cue[params.cmd_cue_idx_out]);
      }
    }

    if(deviceparms->cmd_cue_resp[params.cmd_cue_idx_out] != NULL)
    {
      usleep(TMC_GDS_DELAY);

      if(tmc_read() < 1)
      {
        printf("Can not read from device.\n");
        line = __LINE__;
        goto OUT_ERROR;
      }

      if(params.is_esp32)  /* "<reply>;1", or only "1" for an unknown query */
      {
        char *sep = strrchr(device->buf, ';');

        if(sep != NULL)  *sep = 0;
        else  device->buf[0] = 0;
      }

      strlcpy(deviceparms->cmd_cue_resp[params.cmd_cue_idx_out], device->buf, 128);
    }

    if((!strncmp(deviceparms->cmd_cue[params.cmd_cue_idx_out], ":TLHA", 5)) ||
       ((!strncmp(deviceparms->cmd_cue[params.cmd_cue_idx_out], ":CHAN", 5)) &&
       (!strncmp(deviceparms->cmd_cue[params.cmd_cue_idx_out] + 6, ":SCAL ", 6))))
    {
      usleep(TMC_GDS_DELAY);

      if(tmc_write(":TRIG:EDG:LEV?") != 14)
      {
        printf("Can not write to device.\n");
        line = __LINE__;
        goto OUT_ERROR;
      }

      if(tmc_read() < 1)
      {
        printf("Can not read from device.\n");
        line = __LINE__;
        goto OUT_ERROR;
      }

      params.triggeredgelevel = atof(device->buf);

      params.job = TMC_THRD_JOB_TRIGEDGELEV;
    }
    else if(!strncmp(deviceparms->cmd_cue[params.cmd_cue_idx_out], ":TIM:DEL:ENAB 1", 15))
      {
        usleep(TMC_GDS_DELAY);

        if(tmc_write(":TIM:DEL:OFFS?") != 14)
        {
          printf("Can not write to device.\n");
          line = __LINE__;
          goto OUT_ERROR;
        }

        if(tmc_read() < 1)
        {
          printf("Can not read from device.\n");
          line = __LINE__;
          goto OUT_ERROR;
        }

        params.timebasedelayoffset = atof(device->buf);

        usleep(TMC_GDS_DELAY);

        if(tmc_write(":TIM:DEL:SCAL?") != 14)
        {
          printf("Can not write to device.\n");
          line = __LINE__;
          goto OUT_ERROR;
        }

        if(tmc_read() < 1)
        {
          printf("Can not read from device.\n");
          line = __LINE__;
          goto OUT_ERROR;
        }

        params.timebasedelayscale = atof(device->buf);

        params.job = TMC_THRD_JOB_TIMDELAY;
      }

    if(params.math_fft && params.is_esp32)
    {
      /* show 0 Hz at the left border up to 0.6 x samplerate at the right border */
      double fft_sf = 0;

      if(!strncmp(deviceparms->cmd_cue[params.cmd_cue_idx_out], ":TIM:SCAL ", 10))
      {
        double tscale = atof(deviceparms->cmd_cue[params.cmd_cue_idx_out] + 10);

        if(tscale > 0)  fft_sf = 100.0 / tscale;
      }
      else if(!strncmp(deviceparms->cmd_cue[params.cmd_cue_idx_out], ":MATH:OPER FFT", 14))
        {
          fft_sf = params.current_screen_sf;
        }

      if(fft_sf > 0)
      {
        params.math_fft_hscale = fft_sf / 20.0;

        params.math_fft_hcenter = params.math_fft_hscale * 6.0;

        params.job = TMC_THRD_JOB_FFTHZDIV;
      }
    }
    else if(params.math_fft)
    {
      if((!strncmp(deviceparms->cmd_cue[params.cmd_cue_idx_out], ":TIM:SCAL ", 10)) ||
         (!strncmp(deviceparms->cmd_cue[params.cmd_cue_idx_out], ":MATH:OPER FFT", 14)) ||
         (!strncmp(deviceparms->cmd_cue[params.cmd_cue_idx_out], ":CALC:MODE FFT", 14)))
      {
        usleep(TMC_GDS_DELAY * 10);

        if(params.modelserie != 1)
        {
          if(tmc_write(":CALC:FFT:HSP?") != 14)
          {
            line = __LINE__;
            goto OUT_ERROR;
          }
        }
        else
        {
          if(tmc_write(":MATH:FFT:HSC?") != 14)
          {
            printf("Can not write to device.\n");
            line = __LINE__;
            goto OUT_ERROR;
          }
        }

        if(tmc_read() < 1)
        {
          printf("Can not read from device.\n");
          line = __LINE__;
          goto OUT_ERROR;
        }

        params.math_fft_hscale = atof(device->buf);

        usleep(TMC_GDS_DELAY);

        if(params.modelserie != 1)
        {
          if(tmc_write(":CALC:FFT:HCEN?") != 15)
          {
            line = __LINE__;
            goto OUT_ERROR;
          }
        }
        else
        {
          if(tmc_write(":MATH:FFT:HCEN?") != 15)
          {
            printf("Can not write to device.\n");
            line = __LINE__;
            goto OUT_ERROR;
          }
        }

        if(tmc_read() < 1)
        {
          printf("Can not read from device.\n");
          line = __LINE__;
          goto OUT_ERROR;
        }

        params.math_fft_hcenter = atof(device->buf);

        params.job = TMC_THRD_JOB_FFTHZDIV;
      }
    }

    params.cmd_cue_idx_out++;

    params.cmd_cue_idx_out %= TMC_CMD_CUE_SZ;

    cmd_sent = 1;
  }

  if(cmd_sent)
  {
    params.frame_mask = 0;

    h_busy = 0;

    params.result = TMC_THRD_RESULT_CMD;

    return;
  }

  if(params.has_frames)
  {
    params.error_stat = read_frame();
  }
  else
  {
    params.error_stat = get_devicestatus();
  }

  if(params.error_stat)
  {
    h_busy = 0;

    return;
  }

  if(!params.connected)
  {
    h_busy = 0;

    return;
  }

  for(i=0; i<MAX_CHNS; i++)
  {
    if(!params.chandisplay[i])  // Download data only when channel is switched on
    {
      continue;
    }

    chns++;
  }

  if(params.la_display)  chns++;

  if(!chns)
  {
    h_busy = 0;

    return;
  }

  params.result = TMC_THRD_RESULT_SCRN;

  if(params.has_frames && !params.frame_chan[0] && !params.frame_chan[1] && !params.frame_logic)
  {
    params.wavebufsz = params.frame_samples;  /* same capture as before */

    h_busy = 0;

    return;
  }

//struct waveform_preamble wfp;

//  if(params.triggerstatus != 1)  // Don't download waveform data when triggerstatus is "wait"
  if(1)
  {
    for(i=0; i<MAX_CHNS; i++)
    {
      if(!params.chandisplay[i])  // Download data only when channel is switched on
      {
        continue;
      }

///////////////////////////////////////////////////////////

//     tmc_write(":WAV:PRE?");
//
//     n = tmc_read();
//
//     if(n < 0)
//     {
//       strlcpy(str, "Can not read from device.", 512);
//       goto OUT_ERROR;
//     }
//
//     printf("waveform preamble: %s\n", device->buf);
//
//     if(parse_preamble(device->buf, device->sz, &wfp, i))
//     {
//       strlcpy(str, "Preamble parsing error.", 512);
//       goto OUT_ERROR;
//     }
//
//     printf("waveform preamble:\n"
//            "format: %i\n"
//            "type: %i\n"
//            "points: %i\n"
//            "count: %i\n"
//            "xincrement: %e\n"
//            "xorigin: %e\n"
//            "xreference: %e\n"
//            "yincrement: %e\n"
//            "yorigin: %e\n"
//            "yreference: %i\n",
//            wfp.format, wfp.type, wfp.points, wfp.count,
//            wfp.xincrement[i], wfp.xorigin[i], wfp.xreference[i],
//            wfp.yincrement[i], wfp.yorigin[i], wfp.yreference[i]);
//
//     printf("chanoffset[] is %e\n", params.chanoffset[i]);

//     rec_len = wfp.xincrement[i] * wfp.points;

///////////////////////////////////////////////////////////

      if(params.has_frames)
      {
        n = ((i < 2) && params.frame_chan[i]) ? params.frame_samples : 0;

        for(j=0; j<n; j++)
        {
          params.wavebuf[i][j] = (int)params.frame_chan[i][j] - 127;
        }

        goto GOT_SAMPLES;
      }

      snprintf(str, 512, ":WAV:SOUR CHAN%i", i + 1);

      if(tmc_write(str) != 15)
      {
        printf("Can not write to device.\n");
        line = __LINE__;
        goto OUT_ERROR;
      }

      if(tmc_write(":WAV:FORM BYTE") != 14)
      {
        printf("Can not write to device.\n");
        line = __LINE__;
        goto OUT_ERROR;
      }

      if(tmc_write(":WAV:MODE NORM") != 14)
      {
        printf("Can not write to device.\n");
        line = __LINE__;
        goto OUT_ERROR;
      }

      if(tmc_write(":WAV:XOR?") != 9)
      {
        printf("Can not write to device.\n");
        line = __LINE__;
        goto OUT_ERROR;
      }

      if(tmc_read() < 1)
      {
        printf("Can not read from device.\n");
        line = __LINE__;
        goto OUT_ERROR;
      }

      params.xorigin[i] = atof(device->buf);

      if(tmc_write(":WAV:DATA?") != 10)
      {
        printf("Can not write to device.\n");
        line = __LINE__;
        goto OUT_ERROR;
      }

      n = tmc_read();

      if(n < 0)
      {
        printf("Can not read from device. (n is %i)\n", n);
        line = __LINE__;
        goto OUT_ERROR;
      }

      if(n > WAVFRM_MAX_BUFSZ)
      {
        printf("Datablock too big for buffer.\n");
        line = __LINE__;
        goto OUT_ERROR;
      }

      if(n < 32)
      {
        n = 0;
      }

      for(j=0; j<n; j++)
      {
        params.wavebuf[i][j] = (int)(((unsigned char *)device->buf)[j]) - 127;
      }

GOT_SAMPLES:

      if((n >= (params.fftbufsz * 2)) && (params.math_fft == 1) && (i == params.math_fft_src))
      {
        if(params.modelserie == 6)
        {
          y_incr = params.chanscale[i] / 32.0;
        }
        else
        {
          y_incr = params.chanscale[i] / 25.0;
        }

        binsz = (double)params.current_screen_sf / (params.fftbufsz * 2.0);

        /* use the middle part when there are more samples than needed */
        for(j=0, k=(n - (params.fftbufsz * 2)) / 2; j<(params.fftbufsz * 2); j++)
        {
          params.fftbuf_in[j] = params.wavebuf[i][j + k] * y_incr;
        }

        kiss_fftr(params.k_cfg, params.fftbuf_in, params.kiss_fftbuf);

        for(k=0; k<params.fftbufsz; k++)
        {
          params.fftbuf_out[k] = (((params.kiss_fftbuf[k].r * params.kiss_fftbuf[k].r) +
                     (params.kiss_fftbuf[k].i * params.kiss_fftbuf[k].i)) / params.fftbufsz);

          params.fftbuf_out[k] /= params.current_screen_sf;

          if(k==0)  // DC!
          {
            params.fftbuf_out[k] /= 2.0;
          }

          params.fftbuf_out[k] *= binsz;

          if(params.math_fft_unit)  // dBm
          {
            if(params.fftbuf_out[k] < SPECT_LOG_MINIMUM)
            {
              params.fftbuf_out[k] = SPECT_LOG_MINIMUM;
            }
            // convert to deciBel's, not to Bel's!
            params.fftbuf_out[k] = log10(params.fftbuf_out[k]) * 10.0;

            if(params.fftbuf_out[k] < SPECT_LOG_MINIMUM_LOG)
            {
              params.fftbuf_out[k] = SPECT_LOG_MINIMUM_LOG;
            }
          }
          else  // Vrms
          {
            params.fftbuf_out[k] = sqrt(params.fftbuf_out[k]);
          }
        }
      }
    }

    if(params.has_frames)
    {
      if(params.frame_logic)
      {
        for(j=0; j<params.frame_samples; j++)
        {
          params.labuf[j] = params.frame_logic[j * 2] | (params.frame_logic[j * 2 + 1] << 8);
        }

        params.labufsz = params.frame_samples;
      }
    }
    else if(params.la_display)  // non-standard: all 16 logic channels as 16-bit words
    {
      int n_analog = n;

      if(tmc_write(":WAV:SOUR DIG") != 13)
      {
        line = __LINE__;
        goto OUT_ERROR;
      }

      if(tmc_write(":WAV:XOR?") != 9)
      {
        line = __LINE__;
        goto OUT_ERROR;
      }

      if(tmc_read() < 1)
      {
        line = __LINE__;
        goto OUT_ERROR;
      }

      params.la_xorigin = atof(device->buf);

      if(tmc_write(":WAV:DATA?") != 10)
      {
        line = __LINE__;
        goto OUT_ERROR;
      }

      n = tmc_read();

      if(n < 0)
      {
        line = __LINE__;
        goto OUT_ERROR;
      }

      if(n > WAVFRM_MAX_BUFSZ)  n = WAVFRM_MAX_BUFSZ;

      for(j=0; j<(n / 2); j++)
      {
        params.labuf[j] = ((unsigned char *)device->buf)[j * 2] |
                          (((unsigned char *)device->buf)[j * 2 + 1] << 8);
      }

      params.labufsz = n / 2;

      n = n_analog;
    }

    if(params.is_esp32 && !params.has_frames)
    {
      int la_smpls = params.la_display ? params.labufsz : 0;

      for(i=0; i<(MAX_CHNS - 1); i++)
      {
        if(params.chandisplay[i])  break;
      }

      if((la_smpls > 32) || (n > 32))
      {
        if(update_timing((la_smpls > 32) ? params.la_xorigin : params.xorigin[i], (la_smpls > 32) ? la_smpls : n))
        {
          line = __LINE__;
          goto OUT_ERROR;
        }
      }
    }

    params.wavebufsz = params.has_frames ? params.frame_samples : n;
  }
  else  // triggerstatus is "wait"
  {
    params.wavebufsz = 0;
  }

  h_busy = 0;

  return;

OUT_ERROR:

  params.result = TMC_THRD_RESULT_NONE;

  snprintf(str, 512, "An error occurred while reading screen data from device.\n"
               "File %s line %i", __FILE__, line);

  h_busy = 0;

  params.error_line = line;

  params.error_stat = -1;

  return;
}
















