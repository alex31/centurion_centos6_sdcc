include Makefile

$(OUT)/cpp-loop-probe: $(OBJECTS) $(OUT)/cpp-loop-probe.o
	$(LINK) $^ $(LDLIBS) -o $@

-include $(OUT)/cpp-loop-probe.d
