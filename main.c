#include <stdio.h>
#include <sys/stat.h>

int main(int argc, char *argv[]) {
    if (argc != 3) {
        fprintf(stderr, "Usage: /abs_path/source /abs_path/dist\n", argv[0]);
        return 1;
    }

    const char *source = argv[1];
    const char *dist = argv[2];

    if (source[0] != '/' || dist[0] != '/') {
        fprintf(stderr, "Paths must be adsolute\n");
        return 1;
    }

    struct stat source_info;

    if (stat(source, &source_info) == -1){
        perror(source);
        return 1;
    }

    if (!S_ISDIR(source_info.st_mode)) {
        fprintf(stderr, "%s: source must be directory\n", source);
        return 1;
    }

    printf("Source: %s\n", source);
    printf("Dist: %s\n", dist);
    return 0;
}