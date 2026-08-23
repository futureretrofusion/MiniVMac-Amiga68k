/*
 * MiniVMacShared V0.5.20
 * Synchronized Amiga drawer <-> Macintosh HFS volume bridge.
 *
 * Copyright (C) 2026 Future Retro Fusion
 *
 * GPL-2.0-only.
 *
 * This helper intentionally leaves the verified Mini vMac V0.5.19
 * emulator executable unchanged.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <dirent.h>
#include <unistd.h>

#include "hfs.h"

#define SHARE_VERSION "0.5.20"
#define META_DIR ".minivmac_meta"
#define BUF_SIZE 32768
#define PATH_SIZE 768
#define CMD_SIZE 3072

static const char *progname = "MiniVMacShared";

static void hfs_error_message(const char *s)
{
    fprintf(stderr, "%s: %s", progname, s);
    if (hfs_error != NULL)
        fprintf(stderr, ": %s", hfs_error);
    fputc('\n', stderr);
}

static int join_path(char *out, size_t cap,
                     const char *base, const char *leaf)
{
    size_t a = strlen(base);
    size_t b = strlen(leaf);
    int sep = (a != 0 && base[a - 1] != ':' && base[a - 1] != '/');

    if (a + (sep ? 1U : 0U) + b + 1U > cap)
        return -1;

    memcpy(out, base, a);
    if (sep)
        out[a++] = '/';
    memcpy(out + a, leaf, b + 1);
    return 0;
}

static unsigned long hash_string(const char *s)
{
    unsigned long h = 2166136261UL;
    while (*s) {
        h ^= (unsigned char)*s++;
        h *= 16777619UL;
    }
    return h;
}

static void make_hfs_name(const char *src,
                          char out[HFS_MAX_FLEN + 1])
{
    size_t i, n = strlen(src);

    if (n <= HFS_MAX_FLEN) {
        for (i = 0; i < n; ++i)
            out[i] = (src[i] == ':') ? '_' : src[i];
        out[n] = 0;
        if (n == 0)
            strcpy(out, "_");
        return;
    }

    for (i = 0; i < 24; ++i)
        out[i] = (src[i] == ':') ? '_' : src[i];

    sprintf(out + 24, "~%06lx",
            hash_string(src) & 0x00ffffffUL);
    out[31] = 0;
}

static void make_host_name(const char *src,
                           char *out, size_t cap)
{
    size_t i, n;

    if (cap == 0)
        return;

    n = strlen(src);
    if (n >= cap)
        n = cap - 1;

    for (i = 0; i < n; ++i) {
        char c = src[i];
        out[i] = (c == '/' || c == ':') ? '_' : c;
    }
    out[n] = 0;

    if (out[0] == 0 && cap > 1)
        strcpy(out, "_");
}

static int hfs_child(char *out, size_t cap,
                     const char *parent, const char *leaf)
{
    char safe[HFS_MAX_FLEN + 1];
    size_t a, b;

    make_hfs_name(leaf, safe);
    a = strlen(parent);
    b = strlen(safe);

    if (a + b + 2 > cap)
        return -1;

    strcpy(out, parent);
    if (a == 0 || out[a - 1] != ':')
        out[a++] = ':';

    memcpy(out + a, safe, b + 1);
    return 0;
}

static int ensure_dir(const char *path)
{
    struct stat st;

    if (stat(path, &st) == 0)
        return S_ISDIR(st.st_mode) ? 0 : -1;

    return mkdir(path, 0777);
}

static int delete_tree(const char *path)
{
    struct stat st;
    DIR *d;
    struct dirent *de;
    char child[PATH_SIZE];

    if (stat(path, &st) != 0)
        return 0;

    if (!S_ISDIR(st.st_mode))
        return unlink(path);

    d = opendir(path);
    if (!d)
        return -1;

    while ((de = readdir(d)) != NULL) {
        if (!strcmp(de->d_name, ".") ||
            !strcmp(de->d_name, ".."))
            continue;

        if (join_path(child, sizeof(child),
                      path, de->d_name) != 0 ||
            delete_tree(child) != 0) {
            closedir(d);
            return -1;
        }
    }

    closedir(d);
    return rmdir(path);
}

/* Safety fingerprint: name + size + mtime recursively. */
static int fingerprint_rec(const char *root,
                           unsigned long *hash)
{
    DIR *d;
    struct dirent *de;
    struct stat st;
    char path[PATH_SIZE];
    const unsigned char *p;
    unsigned long v;

    d = opendir(root);
    if (!d)
        return -1;

    while ((de = readdir(d)) != NULL) {
        if (!strcmp(de->d_name, ".") ||
            !strcmp(de->d_name, ".."))
            continue;

        if (join_path(path, sizeof(path),
                      root, de->d_name) != 0 ||
            stat(path, &st) != 0) {
            closedir(d);
            return -1;
        }

        p = (const unsigned char *)de->d_name;
        while (*p) {
            *hash ^= *p++;
            *hash *= 16777619UL;
        }

        v = (unsigned long)st.st_size;
        *hash ^= v;
        *hash *= 16777619UL;

        v = (unsigned long)st.st_mtime;
        *hash ^= v;
        *hash *= 16777619UL;

        if (S_ISDIR(st.st_mode) &&
            fingerprint_rec(path, hash) != 0) {
            closedir(d);
            return -1;
        }
    }

    closedir(d);
    return 0;
}

static int fingerprint(const char *root,
                       unsigned long *result)
{
    unsigned long h = 2166136261UL;

    if (fingerprint_rec(root, &h) != 0)
        return -1;

    *result = h;
    return 0;
}

static void metadata_paths(const char *root,
                           const char *hfs_path,
                           char *meta, size_t meta_cap,
                           char *rsrc, size_t rsrc_cap)
{
    char dir[PATH_SIZE];
    char leaf[64];
    unsigned long h = hash_string(hfs_path);

    join_path(dir, sizeof(dir), root, META_DIR);

    sprintf(leaf, "%08lx.meta", h);
    join_path(meta, meta_cap, dir, leaf);

    sprintf(leaf, "%08lx.rsrc", h);
    join_path(rsrc, rsrc_cap, dir, leaf);
}

static void load_metadata(const char *root,
                          const char *hfs_path,
                          char type[5],
                          char creator[5],
                          short *flags,
                          time_t *created,
                          time_t *modified)
{
    char meta[PATH_SIZE], rsrc[PATH_SIZE];
    char line[256];
    FILE *f;

    strcpy(type, "BINA");
    strcpy(creator, "????");
    *flags = 0;
    *created = 0;
    *modified = 0;

    metadata_paths(root, hfs_path,
                   meta, sizeof(meta),
                   rsrc, sizeof(rsrc));

    f = fopen(meta, "rb");
    if (!f)
        return;

    while (fgets(line, sizeof(line), f)) {
        if (!strncmp(line, "type=", 5)) {
            strncpy(type, line + 5, 4);
            type[4] = 0;
        } else if (!strncmp(line, "creator=", 8)) {
            strncpy(creator, line + 8, 4);
            creator[4] = 0;
        } else if (!strncmp(line, "flags=", 6)) {
            *flags = (short)strtol(line + 6, NULL, 0);
        } else if (!strncmp(line, "created=", 8)) {
            *created = (time_t)strtoul(line + 8, NULL, 10);
        } else if (!strncmp(line, "modified=", 9)) {
            *modified = (time_t)strtoul(line + 9, NULL, 10);
        }
    }

    fclose(f);
}

static int save_metadata(const char *root,
                         const char *hfs_path,
                         const hfsdirent *ent)
{
    char dir[PATH_SIZE];
    char meta[PATH_SIZE], rsrc[PATH_SIZE];
    FILE *f;

    if (join_path(dir, sizeof(dir),
                  root, META_DIR) != 0 ||
        ensure_dir(dir) != 0)
        return -1;

    metadata_paths(root, hfs_path,
                   meta, sizeof(meta),
                   rsrc, sizeof(rsrc));

    f = fopen(meta, "wb");
    if (!f)
        return -1;

    fprintf(f, "path=%s\n", hfs_path);
    fprintf(f, "type=%.4s\n", ent->u.file.type);
    fprintf(f, "creator=%.4s\n", ent->u.file.creator);
    fprintf(f, "flags=%d\n", (int)ent->fdflags);
    fprintf(f, "created=%lu\n",
            (unsigned long)ent->crdate);
    fprintf(f, "modified=%lu\n",
            (unsigned long)ent->mddate);

    fclose(f);
    return 0;
}

static int import_file(hfsvol *vol,
                       const char *host_path,
                       const char *hfs_path,
                       const char *root)
{
    FILE *in, *rf;
    hfsfile *out;
    unsigned char buf[BUF_SIZE];
    size_t n;
    char type[5], creator[5];
    char meta[PATH_SIZE], rsrc[PATH_SIZE];
    short flags;
    time_t created, modified;
    hfsdirent ent;

    load_metadata(root, hfs_path,
                  type, creator, &flags,
                  &created, &modified);

    in = fopen(host_path, "rb");
    if (!in)
        return -1;

    out = hfs_create(vol, hfs_path, type, creator);
    if (!out) {
        fclose(in);
        return -1;
    }

    while ((n = fread(buf, 1, sizeof(buf), in)) != 0) {
        if (hfs_write(out, buf, (unsigned long)n) !=
            (unsigned long)n) {
            hfs_close(out);
            fclose(in);
            return -1;
        }
    }

    fclose(in);

    metadata_paths(root, hfs_path,
                   meta, sizeof(meta),
                   rsrc, sizeof(rsrc));

    rf = fopen(rsrc, "rb");
    if (rf) {
        if (hfs_setfork(out, 1) != 0) {
            fclose(rf);
            hfs_close(out);
            return -1;
        }

        while ((n = fread(buf, 1, sizeof(buf), rf)) != 0) {
            if (hfs_write(out, buf, (unsigned long)n) !=
                (unsigned long)n) {
                fclose(rf);
                hfs_close(out);
                return -1;
            }
        }

        fclose(rf);
    }

    if (hfs_close(out) != 0)
        return -1;

    if (hfs_stat(vol, hfs_path, &ent) == 0) {
        ent.fdflags = flags;
        if (created)
            ent.crdate = created;
        if (modified)
            ent.mddate = modified;
        memcpy(ent.u.file.type, type, 5);
        memcpy(ent.u.file.creator, creator, 5);
        (void)hfs_setattr(vol, hfs_path, &ent);
    }

    return 0;
}

static int import_dir(hfsvol *vol,
                      const char *root,
                      const char *host_dir,
                      const char *hfs_dir)
{
    DIR *d;
    struct dirent *de;
    struct stat st;
    char host_path[PATH_SIZE];
    char hfs_path[PATH_SIZE];

    d = opendir(host_dir);
    if (!d)
        return -1;

    while ((de = readdir(d)) != NULL) {
        if (!strcmp(de->d_name, ".") ||
            !strcmp(de->d_name, "..") ||
            !strcmp(de->d_name, META_DIR))
            continue;

        if (join_path(host_path, sizeof(host_path),
                      host_dir, de->d_name) != 0 ||
            hfs_child(hfs_path, sizeof(hfs_path),
                      hfs_dir, de->d_name) != 0 ||
            stat(host_path, &st) != 0) {
            closedir(d);
            return -1;
        }

        if (S_ISDIR(st.st_mode)) {
            if (hfs_mkdir(vol, hfs_path) != 0 ||
                import_dir(vol, root,
                           host_path, hfs_path) != 0) {
                closedir(d);
                return -1;
            }
        } else if (S_ISREG(st.st_mode)) {
            if (import_file(vol, host_path,
                            hfs_path, root) != 0) {
                closedir(d);
                return -1;
            }
        }
    }

    closedir(d);
    return 0;
}

static int export_file(hfsvol *vol,
                       const char *hfs_path,
                       const char *host_path,
                       const char *root,
                       const hfsdirent *ent)
{
    hfsfile *in;
    FILE *out, *rf;
    unsigned char buf[BUF_SIZE];
    unsigned long n;
    char meta[PATH_SIZE], rsrc[PATH_SIZE];

    in = hfs_open(vol, hfs_path);
    if (!in)
        return -1;

    out = fopen(host_path, "wb");
    if (!out) {
        hfs_close(in);
        return -1;
    }

    while ((n = hfs_read(in, buf, sizeof(buf))) != 0) {
        if (n == (unsigned long)-1 ||
            fwrite(buf, 1, n, out) != n) {
            fclose(out);
            hfs_close(in);
            return -1;
        }
    }

    fclose(out);

    if (save_metadata(root, hfs_path, ent) != 0) {
        hfs_close(in);
        return -1;
    }

    if (ent->u.file.rsize != 0) {
        metadata_paths(root, hfs_path,
                       meta, sizeof(meta),
                       rsrc, sizeof(rsrc));

        rf = fopen(rsrc, "wb");
        if (!rf) {
            hfs_close(in);
            return -1;
        }

        if (hfs_setfork(in, 1) != 0) {
            fclose(rf);
            hfs_close(in);
            return -1;
        }

        while ((n = hfs_read(in, buf, sizeof(buf))) != 0) {
            if (n == (unsigned long)-1 ||
                fwrite(buf, 1, n, rf) != n) {
                fclose(rf);
                hfs_close(in);
                return -1;
            }
        }

        fclose(rf);
    }

    return hfs_close(in);
}

static int export_dir(hfsvol *vol,
                      const char *hfs_dir,
                      const char *host_dir,
                      const char *root)
{
    hfsdir *d;
    hfsdirent ent;
    char host_name[256];
    char host_path[PATH_SIZE];
    char hfs_path[PATH_SIZE];

    d = hfs_opendir(vol, hfs_dir);
    if (!d)
        return -1;

    while (hfs_readdir(d, &ent) == 0) {
        make_host_name(ent.name,
                       host_name, sizeof(host_name));

        if (join_path(host_path, sizeof(host_path),
                      host_dir, host_name) != 0 ||
            hfs_child(hfs_path, sizeof(hfs_path),
                      hfs_dir, ent.name) != 0) {
            hfs_closedir(d);
            return -1;
        }

        if (ent.flags & HFS_ISDIR) {
            if (ensure_dir(host_path) != 0 ||
                export_dir(vol, hfs_path,
                           host_path, root) != 0) {
                hfs_closedir(d);
                return -1;
            }
        } else {
            if (export_file(vol, hfs_path,
                            host_path, root, &ent) != 0) {
                hfs_closedir(d);
                return -1;
            }
        }
    }

    return hfs_closedir(d);
}

static int create_hfs_image(const char *host_dir,
                            const char *image,
                            const char *volume_name,
                            unsigned long size_mb)
{
    FILE *f;
    unsigned long bytes;
    hfsvol *vol;

    bytes = size_mb * 1024UL * 1024UL;

    f = fopen(image, "wb");
    if (!f) {
        perror(image);
        return -1;
    }

    if (fseek(f, (long)(bytes - 1), SEEK_SET) != 0 ||
        fputc(0, f) == EOF) {
        fclose(f);
        return -1;
    }
    fclose(f);

    /* Same unpartitioned format call used by hfsutils' hformat. */
    if (hfs_format(image, 0, 0,
                   volume_name, 0, NULL) == -1) {
        hfs_error_message("HFS format failed");
        return -1;
    }

    vol = hfs_mount(image, 0, HFS_MODE_RDWR);
    if (!vol) {
        hfs_error_message("fresh HFS image mount failed");
        return -1;
    }

    if (import_dir(vol, host_dir,
                   host_dir, ":") != 0) {
        hfs_error_message("host drawer import failed");
        hfs_umount(vol);
        return -1;
    }

    if (hfs_umount(vol) != 0) {
        hfs_error_message("HFS image close failed");
        return -1;
    }

    return 0;
}

static int transactional_export(const char *image,
                                const char *host_dir,
                                unsigned long initial_fp)
{
    char new_dir[PATH_SIZE];
    char old_dir[PATH_SIZE];
    char meta_dir[PATH_SIZE];
    unsigned long current_fp;
    unsigned long stamp;
    hfsvol *vol;

    if (fingerprint(host_dir, &current_fp) != 0)
        return -1;

    stamp = (unsigned long)time(NULL);

    sprintf(new_dir, "%s.minivmac-new-%lu",
            host_dir, stamp);
    sprintf(old_dir, "%s.minivmac-prev-%lu",
            host_dir, stamp);

    (void)delete_tree(new_dir);

    if (mkdir(new_dir, 0777) != 0)
        return -1;

    if (join_path(meta_dir, sizeof(meta_dir),
                  new_dir, META_DIR) != 0 ||
        mkdir(meta_dir, 0777) != 0) {
        delete_tree(new_dir);
        return -1;
    }

    vol = hfs_mount(image, 0, HFS_MODE_RDONLY);
    if (!vol) {
        hfs_error_message("HFS export mount failed");
        delete_tree(new_dir);
        return -1;
    }

    if (export_dir(vol, ":", new_dir, new_dir) != 0) {
        hfs_error_message("HFS export failed");
        hfs_umount(vol);
        delete_tree(new_dir);
        return -1;
    }

    if (hfs_umount(vol) != 0) {
        delete_tree(new_dir);
        return -1;
    }

    if (current_fp != initial_fp) {
        fprintf(stderr,
                "%s: HOST DRAWER CHANGED WHILE MAC WAS RUNNING.\n"
                "%s: original drawer NOT overwritten.\n"
                "%s: Mac-side result preserved at %s\n",
                progname, progname, progname, new_dir);
        return 2;
    }

    if (rename(host_dir, old_dir) != 0) {
        perror("share backup rename");
        delete_tree(new_dir);
        return -1;
    }

    if (rename(new_dir, host_dir) != 0) {
        perror("share replacement rename");
        (void)rename(old_dir, host_dir);
        return -1;
    }

    if (delete_tree(old_dir) != 0) {
        fprintf(stderr,
                "%s: warning: old share backup remains: %s\n",
                progname, old_dir);
    }

    return 0;
}

static int recover_image(const char *image,
                         const char *shared)
{
    char out_dir[PATH_SIZE];
    char meta_dir[PATH_SIZE];
    unsigned long stamp;
    hfsvol *vol;
    int rc;

    stamp = (unsigned long)time(NULL);
    sprintf(out_dir, "%s.recovered-%lu",
            shared, stamp);

    if (mkdir(out_dir, 0777) != 0) {
        perror(out_dir);
        return 1;
    }

    if (join_path(meta_dir, sizeof(meta_dir),
                  out_dir, META_DIR) != 0 ||
        mkdir(meta_dir, 0777) != 0) {
        delete_tree(out_dir);
        return 1;
    }

    vol = hfs_mount(image, 0, HFS_MODE_RDONLY);
    if (!vol) {
        hfs_error_message("recovery image mount failed");
        delete_tree(out_dir);
        return 1;
    }

    rc = export_dir(vol, ":", out_dir, out_dir);
    hfs_umount(vol);

    if (rc != 0) {
        delete_tree(out_dir);
        return 1;
    }

    printf("%s: recovered Mac share to %s\n",
           progname, out_dir);
    return 0;
}

static int append_quoted(char *command,
                         size_t cap,
                         size_t *used,
                         const char *arg)
{
    size_t i;

    if (*used + 3 >= cap)
        return -1;

    command[(*used)++] = '"';

    for (i = 0; arg[i]; ++i) {
        char c = arg[i];

        if (c == '"') {
            if (*used + 2 >= cap)
                return -1;
            command[(*used)++] = '\\';
            command[(*used)++] = '"';
        } else {
            if (*used + 1 >= cap)
                return -1;
            command[(*used)++] = c;
        }
    }

    if (*used + 2 >= cap)
        return -1;

    command[(*used)++] = '"';
    command[(*used)++] = ' ';
    command[*used] = 0;
    return 0;
}

static void usage(void)
{
    fprintf(stderr,
        "MiniVMacShared V%s\n"
        "\n"
        "MiniVMacShared --emulator PATH --shared DRAWER [options]\n"
        "               [-- emulator-options]\n"
        "\n"
        "  --shared-name NAME  HFS volume name (default AMIGA)\n"
        "  --shared-size MB    image size 16..1024 MB (default 128)\n"
        "  --recover           recover existing .minivmac.hfv\n"
        "  --force-unlock      clear stale lock after recovery\n",
        SHARE_VERSION);
}

int main(int argc, char **argv)
{
    const char *emulator = NULL;
    const char *shared = NULL;
    const char *volume_name = "AMIGA";
    unsigned long size_mb = 128;
    unsigned long initial_fp;
    int recover = 0;
    int force_unlock = 0;
    int pass_index = -1;
    int i, rc;
    struct stat st;
    FILE *lock_file;
    char image[PATH_SIZE];
    char lock[PATH_SIZE];
    char command[CMD_SIZE];
    size_t used = 0;

    if (argc > 0 && argv[0])
        progname = argv[0];

    for (i = 1; i < argc; ++i) {
        if (!strcmp(argv[i], "--")) {
            pass_index = i + 1;
            break;
        } else if (!strcmp(argv[i], "--emulator") &&
                   i + 1 < argc) {
            emulator = argv[++i];
        } else if (!strcmp(argv[i], "--shared") &&
                   i + 1 < argc) {
            shared = argv[++i];
        } else if (!strcmp(argv[i], "--shared-name") &&
                   i + 1 < argc) {
            volume_name = argv[++i];
        } else if (!strcmp(argv[i], "--shared-size") &&
                   i + 1 < argc) {
            size_mb = strtoul(argv[++i], NULL, 10);
        } else if (!strcmp(argv[i], "--recover")) {
            recover = 1;
        } else if (!strcmp(argv[i], "--force-unlock")) {
            force_unlock = 1;
        } else {
            usage();
            return 2;
        }
    }

    if (!shared || (!recover && !emulator)) {
        usage();
        return 2;
    }

    if (strlen(volume_name) == 0 ||
        strlen(volume_name) > HFS_MAX_VLEN) {
        fprintf(stderr,
                "%s: volume name must be 1..%d chars\n",
                progname, HFS_MAX_VLEN);
        return 2;
    }

    if (size_mb < 16 || size_mb > 1024) {
        fprintf(stderr,
                "%s: --shared-size must be 16..1024\n",
                progname);
        return 2;
    }

    if (strlen(shared) + 32 >= sizeof(image)) {
        fprintf(stderr, "%s: shared path too long\n",
                progname);
        return 2;
    }

    sprintf(image, "%s.minivmac.hfv", shared);
    sprintf(lock, "%s.minivmac.lock", shared);

    if (recover)
        return recover_image(image, shared);

    if (stat(shared, &st) != 0 ||
        !S_ISDIR(st.st_mode)) {
        fprintf(stderr,
                "%s: shared drawer does not exist: %s\n",
                progname, shared);
        return 1;
    }

    if (force_unlock)
        unlink(lock);

    lock_file = fopen(lock, "rb");
    if (lock_file) {
        fclose(lock_file);
        fprintf(stderr,
                "%s: share is locked: %s\n"
                "%s: use --recover first after a crash.\n",
                progname, lock, progname);
        return 1;
    }

    lock_file = fopen(lock, "wb");
    if (!lock_file) {
        perror(lock);
        return 1;
    }

    fprintf(lock_file,
            "version=%s\nstarted=%lu\nimage=%s\n",
            SHARE_VERSION,
            (unsigned long)time(NULL),
            image);
    fclose(lock_file);

    if (fingerprint(shared, &initial_fp) != 0) {
        unlink(lock);
        fprintf(stderr,
                "%s: could not fingerprint host drawer\n",
                progname);
        return 1;
    }

    printf("%s: creating HFS share %s from %s\n",
           progname, volume_name, shared);

    if (create_hfs_image(shared, image,
                         volume_name, size_mb) != 0) {
        unlink(lock);
        return 1;
    }

    command[0] = 0;

    if (append_quoted(command, sizeof(command),
                      &used, emulator) != 0)
        goto command_too_long;

    if (pass_index >= 0) {
        for (i = pass_index; i < argc; ++i) {
            if (append_quoted(command, sizeof(command),
                              &used, argv[i]) != 0)
                goto command_too_long;
        }
    }

    /* Add the share as one ordinary explicit Mini vMac disk image. */
    if (append_quoted(command, sizeof(command),
                      &used, image) != 0)
        goto command_too_long;

    printf("%s: launching Mini vMac\n", progname);
    rc = system(command);

    if (rc != 0) {
        fprintf(stderr,
                "%s: Mini vMac returned %d.\n"
                "%s: original drawer untouched.\n"
                "%s: recovery image kept: %s\n"
                "%s: lock kept intentionally.\n",
                progname, rc, progname,
                progname, image, progname);
        return rc ? rc : 1;
    }

    printf("%s: clean exit; synchronizing back to %s\n",
           progname, shared);

    rc = transactional_export(image,
                              shared,
                              initial_fp);

    if (rc == 2) {
        unlink(lock);
        return 3;
    }

    if (rc != 0) {
        fprintf(stderr,
                "%s: sync failed; image and lock preserved.\n",
                progname);
        return 1;
    }

    unlink(lock);
    printf("%s: shared volume synchronization complete.\n",
           progname);
    return 0;

command_too_long:
    fprintf(stderr, "%s: launch command too long\n",
            progname);
    unlink(lock);
    return 2;
}
