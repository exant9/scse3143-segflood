CC = qcc -Vgcc_ntox86_64
CFLAGS = -O2 -g -std=c11 -Wall -Wextra -Werror
LDLIBS =
sources = src/main.c src/edge.c src/transport.c
headers = src/flood.h src/cpu_profile.h

flood_demo: $(sources) $(headers)
	$(CC) $(CFLAGS) -o $@ $(sources) $(LDLIBS)

flood_profile: $(sources) $(headers)
	$(CC) $(CFLAGS) -DFLOOD_PROFILE -o $@ $(sources) $(LDLIBS)

host: $(sources) $(headers)
	gcc $(CFLAGS) -pthread -o flood_demo_host $(sources)

host-fifo: $(sources) $(headers)
	gcc $(CFLAGS) -DFLOOD_HOST_FIFO_CHECK -pthread -o flood_demo_host_fifo $(sources)

.PHONY: host host-fifo
