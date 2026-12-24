VERSION := ws_esp/$(shell git log -1 --format=%cs).$(shell git rev-list --count HEAD)
export WS_VERSION := $(VERSION)
.PHONY: build cli test dist clean
build:
	pio run
cli:
	go build -o build/wsesp ./cli
test:
	mkdir -p build
	$(CXX) -std=c++17 -Wall -Wextra -Isrc -I.pio/libdeps/esp32/ArduinoJson/src tests/cycle.cpp -o build/cycle-test
	build/cycle-test
	$(CXX) -std=c++17 -Wall -Wextra -Isrc tests/sensor.cpp -o build/sensor-test
	build/sensor-test
	go test ./...
dist: build
	python3 tools/dist.py
clean:
	python3 -c "import shutil; [shutil.rmtree(p,ignore_errors=True) for p in ('build','dist','.pio/build')]"
