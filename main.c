#include <stdio.h>
#include <sys/stat.h>
#include <errno.h>
#include <unistd.h>
#include <fcntl.h>
#include <dirent.h>

int copy_file(const char *source, const char *dist) {
    int result = 1;
    int dist_fd = -1;

    int source_fd = open(source, O_RDONLY);
    if (source_fd == -1) {
        perror(source);
        return 1;
    }

    dist_fd = open(dist, O_WRONLY | O_CREAT| O_EXCL, 0666);
    if (dist_fd == -1) {
        perror(dist);
        goto cleanup;
    }

    char buffer[1024];

    while (1) {
        ssize_t bytes_read = read(source_fd, buffer, sizeof(buffer));

        if (bytes_read == -1) {
            if (errno == EINTR) {
                continue;
            }

            perror(source);
            goto cleanup;
        }

        if (bytes_read == 0) {
            break;
        }

        ssize_t bytes_written = 0;

        while (bytes_written < bytes_read) {
            ssize_t count = write(dist_fd, buffer + bytes_written, (size_t)(bytes_read - bytes_written));

            if (count == -1) {
                if (errno == EINTR) {
                    continue;
                }

                perror(dist);
                goto cleanup;
            }

            if (count == 0) {
                fprintf(stderr, "%s: write made no progress\n", dist);
                goto cleanup;
            }

            bytes_written += count;
        }
    }

    result = 0;

    cleanup:
        if (dist_fd != -1) {
            if (close(dist_fd) == -1) {
                perror(dist);
                result = 1;
            }
        }

        if (close(source_fd) == -1) {
            perror(source);
            result = 1;
        }

        return result;
}

int copy_directory(const char *source, const char *dist) {
    DIR *directory = opendir(source);
    if (directory == NULL) {
        perror(source);
        return 1;
    }

    int result = 1;

    if (mkdir(dist, 0777) == -1) {
        perror(dist);
        goto cleanup;
    }

    result = 0;

    cleanup:
        if (closedir(directory) == -1) {
            perror(source);
            result = 1;
        }

        return result;
}

int main(int argc, char *argv[]) {
    if (argc != 3) {
        fprintf(stderr, "Usage: %s /abs_path/source /abs_path/dist\n", argv[0]);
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

    int res = copy_directory(source, dist);
    printf("Result: %d\n", res);
    
    return res;
}