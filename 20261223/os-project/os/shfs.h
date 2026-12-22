#ifndef SHFS_H
#define SHFS_H
/* 파일/디렉터리를 다루는 쉘 내장 명령들 (shell.c 의 명령 표에서 사용) */
void cmd_ls(int argc, char **argv);
void cmd_cat(int argc, char **argv);
void cmd_write(int argc, char **argv);
void cmd_append(int argc, char **argv);
void cmd_rm(int argc, char **argv);
void cmd_mkdir(int argc, char **argv);
void cmd_rmdir(int argc, char **argv);
void cmd_cd(int argc, char **argv);
void cmd_pwd(int argc, char **argv);
void cmd_mv(int argc, char **argv);
void cmd_cp(int argc, char **argv);
void cmd_touch(int argc, char **argv);
void cmd_tree(int argc, char **argv);
void cmd_stat(int argc, char **argv);
void cmd_df(int argc, char **argv);
void cmd_format(int argc, char **argv);
void cmd_fstest(int argc, char **argv);
#endif
