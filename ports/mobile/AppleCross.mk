# Invoked by tools/build-ios-xcframework.py for one architecture and SDK.
CXX := ./.bolt-zig c++ -target $(TARGET)
CXXFLAGS := -std=c++20 -O2 -g0 -DNDEBUG -DBOLT_INTERPRETER_ONLY -fPIC -I.bolt-source/include -idirafter .darwin-headers -MMD -MP
ifeq ($(findstring aarch64,$(TARGET))$(findstring simulator,$(TARGET)),aarch64simulator)
CXXFLAGS += -mcpu=apple_m1
endif
OBJECTS := $(addprefix obj/,$(SOURCES:.cpp=.o))

libBoltInterpreter.a: $(OBJECTS) .bolt-source/ports/mobile/sources.txt
	$(RM) $@.tmp
	./.bolt-zig ar rcs $@.tmp $(OBJECTS)
	mv $@.tmp $@

obj/%.o: .bolt-source/%.cpp .bolt-source/ports/mobile/AppleCross.mk
	@mkdir -p $(@D)
	$(CXX) $(CXXFLAGS) -c $< -o $@

-include $(OBJECTS:.o=.d)
