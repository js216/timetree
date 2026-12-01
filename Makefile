timetree: timetree.c timetree.h tree_parser.c
	rm -f $@
	$(CC) $^ -o $@

clean:
	rm -f timetree

.PHONY: clean
