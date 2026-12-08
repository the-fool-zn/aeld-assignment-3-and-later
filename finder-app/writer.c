#include <stdio.h>
#include <stdlib.h>
#include <syslog.h>
int main(int argc, char *argv[])
{
    openlog(NULL, 0, LOG_USER);
    if (argc != 3) {
        syslog(LOG_ERR, "Error: Two arguments required - writefile and writestr");
        fprintf(stderr, "Error: Two arguments required - writefile and writestr\n");
        closelog();
        return 1;
    }
    const char *writefile = argv[1];
    const char *writestr = argv[2];
    syslog(LOG_DEBUG, "Writing %s to %s", writestr, writefile);
    FILE *fp = fopen(writefile, "w");
    if (fp == NULL) {
        syslog(LOG_ERR, "Error: Could not open file %s for writing", writefile);
        perror("fopen");
        closelog();
        return 1;
    }
    if (fprintf(fp, "%s", writestr) < 0) {
        syslog(LOG_ERR, "Error: Could not write to file %s", writefile);
        perror("fprintf");
        fclose(fp);
        closelog();
        return 1;
    }
    if (fclose(fp) != 0) {
        syslog(LOG_ERR, "Error: Could not close file %s", writefile);
        perror("fclose");
        closelog();
        return 1;
    }
    closelog();
    return 0;
}
