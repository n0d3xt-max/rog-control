CXX      ?= g++
WINEGXX  ?= wineg++
WINEGCC  ?= winegcc
WINEBLD  ?= winebuild

all: audioeng.dll x86_64-unix/audioeng.dll.so savitech_worker.exe.so savitech_live

audioeng.dll: audioeng.spec
	$(WINEBLD) --dll --fake-module -E audioeng.spec -o audioeng.dll

audioeng.dll.so: audioeng.c audioeng.spec
	$(WINEGCC) -m64 -shared audioeng.c audioeng.spec -o audioeng.dll.so

x86_64-unix/audioeng.dll.so: audioeng.dll.so
	mkdir -p x86_64-unix
	cp audioeng.dll.so x86_64-unix/audioeng.dll.so

savitech_worker.exe.so: savitech_worker.cpp apo_ifaces.h
	$(WINEGXX) -m64 -O2 -std=c++17 savitech_worker.cpp -o savitech_worker.exe.so \
		-lole32 -ladvapi32 -lws2_32 -luuid

savitech_live: savitech_live.cpp
	$(CXX) -O2 -std=c++17 savitech_live.cpp -o savitech_live \
		-lpulse-simple -lpulse -lpthread

clean:
	rm -rf audioeng.dll audioeng.dll.so savitech_worker.exe.so savitech_live x86_64-unix

.PHONY: all clean
