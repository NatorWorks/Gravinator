import os,time,select
B='/usr/share/arduino/hardware/arduino/avr/bootloaders/optiboot/optiboot_atmega328.hex'
def rd(fd,t):
    e=time.time()+t;o=b''
    while time.time()<e:
        if select.select([fd],[],[],.05)[0]: o+=os.read(fd,4096)
    return o
for i in range(2):
    fd=os.open('/tmp/ttyLaser',os.O_RDWR|os.O_NOCTTY); print(rd(fd,3)[-200:]); os.write(fd,b'$32=1\n$I\n'); print(rd(fd,1)); os.write(fd,b'G1F1000\nM3S4\n?'); print(rd(fd,1)); os.close(fd); time.sleep(.5)
