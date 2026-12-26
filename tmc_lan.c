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



#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <locale.h>
#include <time.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <unistd.h>
#include <sys/socket.h>
#include <sys/select.h>
#include <sys/time.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <netdb.h>
#include <errno.h>

#include "tmc_dev.h"
#include "utils.h"
#include "tmc_lan.h"



#define TMC_LAN_TIMEOUT   (5)

#define TMC_TCP_PORT   (5555)

#define MAX_CMD_LEN     (255)
#define MAX_RESP_LEN    (1024 * 1024 * 2)


int sockfd;

struct sockaddr_in inet_address;

struct timeval timeout;

fd_set tcp_fds;  /* filedescriptor pool */




static int tmclan_send(const char *str)
{
  int len;

  fd_set temp_tcp_fds;

  struct timeval temp_timeout;

  memcpy(&temp_tcp_fds, &tcp_fds, sizeof(fd_set));  /* because select overwrites the arguments */

  memcpy(&temp_timeout, &timeout, sizeof(struct timeval));

  len = strlen(str);

  if(select(sockfd + 1, 0, &temp_tcp_fds, 0, &temp_timeout) != -1)
  {
    if(FD_ISSET(sockfd, &temp_tcp_fds))  /* check if our file descriptor is set */
    {
      len = send(sockfd, str, len, MSG_NOSIGNAL);
      if(len == -1)
      {
        perror("*** error *** send()");
      }

      return len;
    }
  }
  else
  {
    perror("*** error *** select()");
  }

  return -1;
}


static int tmclan_recv(char *buf, int sz)
{
  int ret;

  fd_set temp_tcp_fds;

  struct timeval temp_timeout;

  memcpy(&temp_tcp_fds, &tcp_fds, sizeof(fd_set));  /* because select overwrites the arguments */

  memcpy(&temp_timeout, &timeout, sizeof(struct timeval));

  ret = select(sockfd + 1, &temp_tcp_fds, 0, 0, &temp_timeout);
  switch(ret)
  {
    case  0 : return -2;  /* timeout */
    case -1 : return -1;  /* error */
  }

  if(FD_ISSET(sockfd, &temp_tcp_fds))  /* check if our file descriptor is set */
  {
    return recv(sockfd, buf, sz, MSG_NOSIGNAL);
  }

  return -1;
}


struct tmcdev * tmclan_open(const char *host_or_ip)
{
  char ip_address[256]={""};

  struct tmcdev *tmc_device;

  struct addrinfo *addr_result, *res;

  struct sockaddr_in *ipv4_addr;

  if((host_or_ip[0] >= 'a') && (host_or_ip[0] <= 'z'))
  {
    printf("Resolving hostname: %s...\n", host_or_ip);
    if(getaddrinfo(host_or_ip, NULL, NULL, &addr_result))
    {
      printf("Error: getaddrinfo()  file: %s  line: %i", __FILE__, __LINE__);
      return NULL;
    }

    for(res=addr_result; res!=NULL; res=res->ai_next)
    {
      if(res->ai_family == AF_INET)
      {
        if(res->ai_socktype == SOCK_STREAM)
        {
          break;
        }
      }
    }

    if(res == NULL)
    {
      printf("Error: getaddrinfo()  file: %s  line: %i", __FILE__, __LINE__);
      return NULL;
    }

    ipv4_addr = (struct sockaddr_in *)res->ai_addr;
    inet_ntop(AF_INET, &(ipv4_addr->sin_addr), ip_address, INET_ADDRSTRLEN);
    freeaddrinfo(addr_result);
    printf("Resolved hostname %s into address: %s\n", host_or_ip, ip_address);
  }
  else
  {
    strlcpy(ip_address, host_or_ip, 256);
  }

  sockfd = socket(PF_INET, SOCK_STREAM, 0);
  if(sockfd == -1)
  {
    return NULL;
  }

  int tcp_nodelay = 1;  /* turn NODELAY on */

  if(setsockopt(sockfd, IPPROTO_TCP, TCP_NODELAY, (void *)&tcp_nodelay, sizeof tcp_nodelay) == -1)
  {
    return NULL;
  }

  FD_ZERO(&tcp_fds);         /* clear file descriptor pool     */
  FD_SET(sockfd, &tcp_fds);  /* add our filedescriptor to pool */

  timeout.tv_sec = TMC_LAN_TIMEOUT;
  timeout.tv_usec = 0;

  memset(&inet_address, 0, sizeof(struct sockaddr_in));

  inet_address.sin_family = AF_INET;
  if(inet_aton(ip_address, &inet_address.sin_addr) == 0)
  {
    return NULL;
  }
  inet_address.sin_port = htons(TMC_TCP_PORT);

  if(connect(sockfd, (struct sockaddr *) &inet_address, sizeof(struct sockaddr)) < 0)
  {
    return NULL;
  }

  tmc_device = (struct tmcdev *)calloc(1, sizeof(struct tmcdev));
  if(tmc_device == NULL)
  {
    close(sockfd);
    sockfd = -1;
    return NULL;
  }

  tmc_device->hdrbuf = (char *)calloc(1, MAX_RESP_LEN + 1024);
  if(tmc_device->hdrbuf == NULL)
  {
    close(sockfd);
    sockfd = -1;
    free(tmc_device);
    tmc_device = NULL;
    return NULL;
  }

  tmc_device->buf = tmc_device->hdrbuf;

  return tmc_device;
}


void tmclan_close(struct tmcdev *tmc_device)
{
  if(sockfd != -1)
  {
    close(sockfd);
    sockfd = -1;
  }

  if(tmc_device != NULL)
  {
    free(tmc_device->hdrbuf);

    free(tmc_device);

    tmc_device = NULL;
  }
}


int tmclan_write(struct tmcdev *tmc_device __attribute__ ((unused)), const char *cmd)
{
  int i, n, len, qry=0;

  char buf[MAX_CMD_LEN + 16],
       str[256];

  if(sockfd == -1)
  {
    return -1;
  }

  len = strlen(cmd);

  if(len > MAX_CMD_LEN)
  {
    printf("tmc_lan error: command too long\n");

    return -1;
  }

  if(len < 2)
  {
    printf("tmc_lan error: command too short\n");

    return -1;
  }

  if((cmd[len - 1] == '?') || !strncmp(cmd, ":WAV:FRAM? ", 11))
  {
    qry = 1;
  }

  strlcpy(buf, cmd, MAX_CMD_LEN + 16);

  strlcat(buf, "\n", MAX_CMD_LEN + 16);

  if(!(!strncmp(buf, ":TRIG:STAT?", 11) ||  /* don't print these commands to the console */
      !strncmp(buf, ":TRIG:SWE?", 10) ||    /* because they are used repeatedly */
      !strncmp(buf, ":WAV:DATA?", 10) ||
      !strncmp(buf, ":WAV:FRAM?", 10) ||
      !strncmp(buf, ":WAV:MODE NORM", 14) ||
      !strncmp(buf, ":WAV:FORM BYTE", 14) ||
      !strncmp(buf, ":WAV:SOUR CHAN", 14) ||
      !strncmp(buf, ":TRIG:SWE?", 10) ||
      !strncmp(buf, ":ACQ:SRAT?", 10) ||
      !strncmp(buf, ":ACQ:MDEP?", 10) ||
      !strncmp(buf, ":MEAS:COUN:VAL?", 15) ||
      !strncmp(buf, ":FUNC:WREC:OPER?", 16) ||
      !strncmp(buf, ":FUNC:WREP:OPER?", 16) ||
      !strncmp(buf, ":FUNC:WREP:FMAX?", 16) ||
      !strncmp(buf, ":FUNC:WREC:FMAX?", 16) ||
      !strncmp(buf, ":FUNC:WREP:FCUR?", 16) ||
      !strncmp(buf, ":WAV:XOR?", 9)))
  {
    printf("tmc_lan write: %s", buf);
  }

  if((!strncmp(buf, "*RST", 4)) || (!strncmp(buf, ":AUT", 4)))
  {
    qry = 1;
  }

  n = tmclan_send(buf);

  if(n != (len + 1))
  {
    printf("tmclan error: device write error");

    return -1;
  }

  if(!qry)
  {
    for(i=0; i<20; i++)
    {
      usleep(25000);

      if(tmclan_send("*OPC?\n") != 6)
      {
        printf("tmclan error: device write error");

        return -1;
      }

      n = tmclan_recv(str, 128);

      if(n < 0)
      {
        printf("tmclan error: device read error");

        return -1;
      }

      if(n == 2)
      {
        if(str[0] == '1')
        {
          break;
        }
      }
    }
  }

  return len;
}


/*
 * TMC Blockheader #NXXXXXX is used to describe
 * the length of the data stream, wherein, # is the start denoter of
 * the data stream; N is less than or equal to 9; the N figures
 * followed N represents the length of the data stream in bytes.
 * For example, #9001152054. Wherein, N is 9 and 001152054
 * represents that the data stream contains 1152054 bytes
 * effective data.
 */
int tmclan_read(struct tmcdev *tmc_device)
{
  int n, hdr_type_block=1, size=0, num_len=0, payload_sz=0, pkt_sz=0;

  char arr[16];

  if(sockfd == -1)
  {
    return -1;
  }

  tmc_device->hdrbuf[0] = 0;

  tmc_device->sz = 0;

  for(int i=0; ; i++)
  {
    n = tmclan_recv(tmc_device->hdrbuf + size, MAX_RESP_LEN - size);

//    fprintf(stderr, "tmclan_recv():  loop: %i   n: %i\n", i, n);

    if(n == -2)  /* timeout */
    {
      return -2;
    }

    if(n < 1)  /* error, or connection closed by the device */
    {
      return -1;
    }

    size += n;

    if(hdr_type_block)
    {
      if(tmc_device->hdrbuf[0] != '#')  hdr_type_block = 0;
    }

    if(hdr_type_block && !pkt_sz && (size > 2))
    {
      num_len = tmc_device->hdrbuf[1] - '0';
      if((num_len < 1) || (num_len > 9))  return -1;

      if(size > num_len + 2)
      {
        memcpy(arr, tmc_device->hdrbuf + 2, num_len);
        arr[num_len] = 0;
        payload_sz = atoi(arr);

        pkt_sz = payload_sz + num_len + 3;  /* #NXXX....payload...\n */

//        fprintf(stderr, "size: %i  pkt_sz: %i\n", size, pkt_sz);
      }
    }

    if(pkt_sz && (pkt_sz == size) && (tmc_device->hdrbuf[size - 1] == '\n'))
    {
//      fprintf(stderr, "size: %i  pkt_sz: %i\n", size, pkt_sz);
      break;
    }

    if(!hdr_type_block && (tmc_device->hdrbuf[size - 1] == '\n'))
    {
      break;
    }
  }

  if((size < 2) || (size > MAX_RESP_LEN))
  {
    tmc_device->hdrbuf[0] = 0;

    tmc_device->buf[0] = 0;

    return -3;
  }

  tmc_device->hdrbuf[size] = 0;

  if(!hdr_type_block)
  {
    if(tmc_device->hdrbuf[size - 1] == '\n')
    {
      tmc_device->hdrbuf[--size] = 0;
    }

    tmc_device->buf = tmc_device->hdrbuf;

    tmc_device->sz = size;

    return tmc_device->sz;
  }

  if((num_len < 1) || (num_len > 9))  return -1;

  size--;  /* remove the last character ('\n') */

  if(size <= payload_sz)  return -1;

  tmc_device->buf = tmc_device->hdrbuf + num_len + 2;

  tmc_device->sz = payload_sz;

  return tmc_device->sz;
}













