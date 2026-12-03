all:
	./bin/build

test:
	./bin/test

install:
	./bin/install

clean:
	make -C savitech clean
	make -C daemon clean
	make -C cli clean
	rm -rf gui/build

.PHONY: all test install clean
