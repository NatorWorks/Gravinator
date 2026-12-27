// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Sascha Pape
// Runs a real AVR firmware (optiboot + optional GRBL hex) and offers its UART as a pseudo terminal.
// usage: sim <link> <log> <bootloader.hex> [app.hex]     opening the port resets the chip, like DTR on an Arduino
#define _GNU_SOURCE
#include <simavr/sim_avr.h>
#include <simavr/sim_hex.h>
#include <simavr/avr_uart.h>
#include <simavr/avr_ioport.h>
#include <simavr/avr_eeprom.h>
#include <simavr/sim_time.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <poll.h>
#include <time.h>
#include <termios.h>
#include <signal.h>
static avr_t *avr; static int m; static FILE *lg; static int xon=1; static long px,py,pz; static uint8_t portd; static int lastpwm=-1;
static uint8_t txb[1<<16]; static unsigned th,tt;
static uint8_t q[1<<16]; static unsigned qh,qt;
// DROP=n loses one of n bytes while the boot loader runs (bad USB cable)
static int lose(){ static int n=-1; if(n<0) n=getenv("DROP")?atoi(getenv("DROP")):0; return n && avr->pc>=0x7E00 && avr->cycle>1600000 && rand()%n==0; }
static void out(struct avr_irq_t*i,uint32_t v,void*p){ if(lose()) return; q[qh++&65535]=v; }
static void on(struct avr_irq_t*i,uint32_t v,void*p){ xon=1; }
static void off(struct avr_irq_t*i,uint32_t v,void*p){ xon=0; }
static int pwm(){ return (avr->data[0xB0]&0x80)?avr->data[0xB3]:0; }
static void rec(char k){ fprintf(lg,"%c %llu %ld %ld %d",k,(unsigned long long)avr->cycle,px,py,pwm()); if(getenv("ZLOG")) fprintf(lg," %ld",pz); fputc('\n',lg); }
static void pd(struct avr_irq_t*i,uint32_t v,void*p){ uint8_t n=v; uint8_t r=n&~portd; int moved=0;
  if(r&4){px+=(n&32)?-1:1;moved=1;} if(r&8){py+=(n&64)?-1:1;moved=1;} if(r&16){pz+=(n&128)?-1:1;moved=1;} portd=n; if(moved)rec('s'); }
// SIGUSR1: jog cancel arrives in the instant after the move ended (sets EXEC_MOTION_CANCEL in GRBL, address from HANG)
static volatile int hang; static void usr1(int x){ hang=1; }
static avr_irq_t* boot(uint8_t*flash,uint8_t*ee){
  avr=avr_make_mcu_by_name("atmega328p"); avr_init(avr); avr->frequency=16000000; avr->log=0;
  memcpy(avr->flash,flash,32768); avr->codeend=32767; avr->reset_pc=0x7E00; avr->pc=0x7E00; avr->data[0x54]=2;
  avr_eeprom_desc_t d={.ee=ee,.offset=0,.size=1024}; avr_ioctl(avr,AVR_IOCTL_EEPROM_SET,&d);
  uint32_t f=0; avr_ioctl(avr,AVR_IOCTL_UART_GET_FLAGS('0'),&f); f&=~AVR_UART_FLAG_STDIO; f&=~AVR_UART_FLAG_POLL_SLEEP; avr_ioctl(avr,AVR_IOCTL_UART_SET_FLAGS('0'),&f);
  avr_irq_register_notify(avr_io_getirq(avr,AVR_IOCTL_UART_GETIRQ('0'),UART_IRQ_OUTPUT),out,0);
  avr_irq_register_notify(avr_io_getirq(avr,AVR_IOCTL_UART_GETIRQ('0'),UART_IRQ_OUT_XON),on,0);
  avr_irq_register_notify(avr_io_getirq(avr,AVR_IOCTL_UART_GETIRQ('0'),UART_IRQ_OUT_XOFF),off,0);
  avr_irq_register_notify(avr_io_getirq(avr,AVR_IOCTL_IOPORT_GETIRQ('D'),IOPORT_IRQ_PIN_ALL),pd,0);
  // limit switches and buttons are open (pull-ups)
  avr_ioport_external_t e={.name='B',.mask=0x37,.value=0x37}; avr_ioctl(avr,AVR_IOCTL_IOPORT_SET_EXTERNAL('B'),&e);
  e.name='C'; e.mask=e.value=0x27; avr_ioctl(avr,AVR_IOCTL_IOPORT_SET_EXTERNAL('C'),&e);
  for(int i=0;i<6;i++) avr_raise_irq(avr_io_getirq(avr,AVR_IOCTL_IOPORT_GETIRQ('B'),i),1);
  for(int i=0;i<6;i++) avr_raise_irq(avr_io_getirq(avr,AVR_IOCTL_IOPORT_GETIRQ('C'),i),1);
  return avr_io_getirq(avr,AVR_IOCTL_UART_GETIRQ('0'),UART_IRQ_INPUT); }
int main(int c,char**a){
  static uint8_t flash[32768], ee[1024]; memset(flash,0xff,32768); memset(ee,0xff,1024);
  lg=fopen(a[2],"w"); setvbuf(lg,0,_IOFBF,1<<20);
  for(int i=3;i<c;i++){ ihex_chunk_p ch=0; int n=read_ihex_chunks(a[i],&ch); for(int k=0;k<n;k++){ unsigned long b=ch[k].baseaddr, z=ch[k].size; fprintf(stderr,"chunk %lx %lu\n",b,z); if(b<32768) memcpy(flash+b,ch[k].data,b+z>32768?32768-b:z); } }
  avr_irq_t*in=boot(flash,ee);
  m=posix_openpt(O_RDWR|O_NOCTTY|O_NONBLOCK); grantpt(m); unlockpt(m); unlink(a[1]); if(symlink(ptsname(m),a[1])){}
  int s=open(ptsname(m),O_RDWR|O_NOCTTY); struct termios t; tcgetattr(s,&t); cfmakeraw(&t); tcsetattr(s,TCSANOW,&t); close(s);
  struct timespec t0; clock_gettime(CLOCK_MONOTONIC,&t0); uint64_t c0=avr->cycle; int open_=0; uint64_t nextrx=0; double speed=getenv("SPEED")?atof(getenv("SPEED")):1;
  fprintf(stderr,"ready %s\n",ptsname(m));
  signal(SIGUSR1,usr1); int ha=getenv("HANG")?strtol(getenv("HANG"),0,16)&0xffff:0;
  for(;;){
    if(hang){ hang=0; if(ha) avr->data[ha]|=0x40; }
    uint64_t end=open_?avr->cycle+16000:avr->cycle; // 1 ms
    while(avr->cycle<end){ int st=avr_run(avr); if(st==cpu_Done||st==cpu_Crashed){fprintf(stderr,"cpu stopped %d\n",st);return 1;}
      if(avr->pc==0 && avr->data[0x60]){ // simavr keeps the watchdog armed after a watchdog reset, real chips do not
        avr->data[0x60]|=0x10; int k=0x60-32; if(avr->io[k].w.c) avr->io[k].w.c(avr,0x60,0,avr->io[k].w.param); }
      int w=pwm(); if(w!=lastpwm){lastpwm=w;rec('p');}
      if(tt!=th && avr->cycle>=nextrx && xon){ { int l=lose(); uint8_t ch=txb[tt++&65535]; if(!l) avr_raise_irq(in,ch); } nextrx=avr->cycle+1389; } }  // 115200 baud
    if((avr->data[0x6f]&2) && !avr->data[0x88] && !avr->data[0x89]){ // simavr never fires a compare match at 0, the chip does
      if(avr->io[0x88-32].w.c) avr->io[0x88-32].w.c(avr,0x88,100,avr->io[0x88-32].w.param); }
    struct pollfd p={m,POLLIN,0}; poll(&p,1,0);
    int hup=p.revents&POLLHUP;
    if(!hup&&!open_){open_=1; th=tt=qh=qt=0; memcpy(flash,avr->flash,32768); { avr_eeprom_desc_t d={.ee=ee,.offset=0,.size=1024}; avr_ioctl(avr,AVR_IOCTL_EEPROM_GET,&d); }
      avr_terminate(avr); in=boot(flash,ee); nextrx=0; xon=1; c0=0; clock_gettime(CLOCK_MONOTONIC,&t0); portd=0; lastpwm=-1; px=py=pz=0; fprintf(stderr,"reset by open\n");}
    if(hup&&open_){open_=0; fflush(lg);}
    if(p.revents&POLLIN){ char b[4096]; int n=read(m,b,sizeof b); for(int i=0;i<n;i++) txb[th++&65535]=b[i]; }
    while(qt!=qh&&open_){ if(write(m,&q[qt&65535],1)==1) qt++; else break; }
    static int fc; if(++fc%200==0){ fflush(lg); if(getenv("DBG")) fprintf(stderr,"pc %x lr %x sp %x cyc %llu st %d mcusr %x wdt %x\n",avr->pc,avr->data[24],avr->data[0x5d]|avr->data[0x5e]<<8,(unsigned long long)avr->cycle,avr->state,avr->data[0x54],avr->data[0x60]); }
    struct timespec t1; clock_gettime(CLOCK_MONOTONIC,&t1); double el=(t1.tv_sec-t0.tv_sec)+(t1.tv_nsec-t0.tv_nsec)*1e-9, si=(avr->cycle-c0)/16e6/speed;
    if(si>el) usleep((si-el)*1e6); else if(el-si>0.2){ t0=t1; c0=avr->cycle; }
  }
}
