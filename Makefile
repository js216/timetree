timetree: timetree.c timetree.h tree_parser.c
	$(CC) $^ -o $@

clean:
	rm -f timetree

.PHONY: clean
