#define _POSIX_C_SOURCE 200809L
#define _XOPEN_SOURCE 700
#include <stdio.h>
#include <sys/stat.h>
#include <errno.h>
#include <unistd.h>
#include <fcntl.h>
#include <dirent.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>

struct file_task {
    const char *source;
    const char *dist;
    int result;

    pthread_t thread;
    struct file_task *next;
};

int copy_directory(const char *source, const char *dist);

char *join_path(const char *dir, const char *name) {
    size_t dir_length = strlen(dir);
    size_t name_length = strlen(name);

    if (name_length > SIZE_MAX - 2 || dir_length > SIZE_MAX - name_length - 2) {
        fprintf(stderr, "Path is too long\n");
        return NULL;
    }

    size_t buffer_size = dir_length + name_length + 2;

    char *path = malloc(buffer_size);
    if (path == NULL) {
        perror("malloc");
        return NULL;
    }

    const char *slash = "/";

    if (dir_length > 0 && dir[dir_length - 1] == '/') {
        slash = "";
    }

    snprintf(path, buffer_size, "%s%s%s", dir, slash, name);

    return path;
}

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

void *file_worker(void *arg) {
    struct file_task *task = arg;
    task->result = copy_file(task->source, task->dist);

    return NULL;
}

int start_file_copy(char *source, char *dist, struct file_task **tasks) {
    struct file_task *task = malloc(sizeof(*task));

    if (task == NULL) {
        perror("malloc");
        return 1;
    }

    task->source = source;
    task->dist = dist;
    task->result = 1;
    task->next = *tasks;

    int error = pthread_create(&task->thread, NULL, file_worker, task);

    if (error != 0) {
        fprintf(stderr, "pthread_create: %s\n", strerror(error));
        free(task);
        return 1;
    }

    *tasks = task;

    return 0;
}

int wait_file_copies(struct file_task *tasks) {
    int result = 0;

    while (tasks != NULL) {
        struct file_task *task = tasks;

        int error = pthread_join(task->thread, NULL);

        if (error != 0) {
            fprintf(stderr, "pthread_join: %s\n", strerror(error));
            exit(EXIT_FAILURE);
        }

        if (task->result != 0) {
            result = 1;
        }

        tasks = task = task->next;

        free(task->source);
        free(task->dist);
        free(task);
    }

    return result;
}
int copy_entry(const char *source_dir, const char *dist_dir, const char *name, struct file_task **tasks) {
    int result = 1;
    
    char *source_path = join_path(source_dir, name);
    if (source_path == NULL) {
        return 1;
    }

    char *dist_path = join_path(dist_dir, name);
    if (dist_path == NULL)  {
        free(source_path);
        return 1;
    }

    struct stat info;

    if (lstat(source_path, &info) == -1) {
        perror(source_path);
        goto cleanup;
    }

    if (S_ISLNK(info.st_mode)) {
        result = 0;
        goto cleanup;
    }

    if (stat(source_path, &info) == -1) {
        perror(source_path);
        goto cleanup;
    }

    if (S_ISREG(info.st_mode)) {
        if (start_file_copy(source_path, dist_path, tasks) != 0) {
            goto cleanup;
        }

        return 0;
    } else if (S_ISDIR(info.st_mode)) {
        result = copy_directory(source_path, dist_path);
    } else {
        result = 0;
    }

    cleanup:
        free(dist_path);
        free(source_path);

        return result;
}

int check_dir_relationship(const char *source, const char *dist) {
    char *real_source = realpath(source, NULL);
    if (real_source == NULL) {
        perror(source);
        return 1;
    }

    char *real_dist = realpath(dist, NULL);
    if (real_dist == NULL) {
        perror(dist);
        free(real_source);
        return 1;
    }

    size_t source_length = strlen(real_source);
    int result = 0;

    if (strcmp(real_source, real_dist) == 0) {
        fprintf(stderr, "Source and dest are the same dir\n");
        result = 1;
    } else if (strncmp(real_source, real_dist, source_length) == 0 && (source_length == 1 || real_dist[source_length] == '/')) {
        fprintf(stderr, "Dest is insade the source dir\n");
        result = 1;
    }

    free(real_dist);
    free(real_source);

    return result;
}

int copy_directory(const char *source, const char *dist) {
    struct file_task *tasks = NULL;
    DIR *directory = opendir(source);
    if (directory == NULL) {
        perror(source);
        return 1;
    }

    int result = 1;
    struct dirent *entry = NULL;

    if (mkdir(dist, 0777) == -1) {
        perror(dist);
        goto cleanup;
    }

    if (check_dir_relationship(source, dist) != 0) {
        if (rmdir(dist) == -1) {
            perror(dist);
        }

        goto cleanup;
    }

    errno = 0;
    long name_max = pathconf(source, _PC_NAME_MAX);
    if (name_max == -1) {
        if (errno != 0) {
            perror(source);
        } else {
            fprintf(stderr, "%s: max.length filename\n", source);
        }

        goto cleanup;
    }

    if ((uintmax_t)name_max > SIZE_MAX - sizeof(struct dirent) - 1) {
        fprintf(stderr, "%s: der entry buffer is too large\n", source);
        goto cleanup;
    }

    size_t buffer_size = sizeof(struct dirent) + (size_t)name_max + 1;
    entry = malloc(buffer_size);
    if (entry == NULL) {
        perror("malloc");
        goto cleanup;
    }

    while (1) {
        struct dirent *current = NULL;

        int error = readdir_r(directory, entry, &current);

        if (error != 0) {
            fprintf(stderr, "%s: readdir_r %s\n", source, strerror(error));
            goto cleanup;
        }

        if (current == NULL) {
            break;
        }

        if (strcmp(current->d_name, ".") == 0 || strcmp(current->d_name, "..") == 0) {
            continue;
        }

       if (copy_entry(source, dist, current->d_name, &tasks) != 0) {
        goto cleanup;
       }
    }

    result = 0;

    cleanup:
        if (wait_file_copies(tasks) != 0) {
            result = 1;
        }
        
        free(entry);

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