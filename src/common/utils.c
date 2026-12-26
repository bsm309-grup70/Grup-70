/*
 * utils.c
 *
 * utils.h'deki zaman, uyuma ve log fonksiyonları.
 */
#include "utils.h"

#include <errno.h>
#include <pthread.h>
#include <stdarg.h>

/* Program başlangıç zamanı (CLOCK_MONOTONIC, ns) */
static long long baslangic_ns = 0;

/* Log ayarları */
static FILE *log_hedef = NULL;          /* NULL ise sadece stdout              */
static int log_seviye = LOG_OLAY;       /* yazılacak en yüksek seviye           */
static int log_ayrinti_sn = 0;          /* ayrıntılı log süresi (0 = hep)       */
static pthread_mutex_t log_kilidi = PTHREAD_MUTEX_INITIALIZER; /* iki thread aynı anda yazınca satırlar karışmasın */

long long simdi_ns(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long long)ts.tv_sec * 1000000000LL + ts.tv_nsec;
}

void zaman_baslat(void)
{
    baslangic_ns = simdi_ns();
}

double gecen_ms(void)
{
    return (double)(simdi_ns() - baslangic_ns) / 1e6;
}

struct timespec mutlak_zaman_ekle(int ms)
{
    /* timedlock ve timedwait CLOCK_REALTIME'a göre mutlak zaman istiyor, monotonic değil */
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    ts.tv_sec += ms / 1000;
    ts.tv_nsec += (long)(ms % 1000) * 1000000L;
    if (ts.tv_nsec >= 1000000000L) {     /* ns 1 saniyeyi geçtiyse saniyeye aktarıyorum */
        ts.tv_sec += 1;
        ts.tv_nsec -= 1000000000L;
    }
    return ts;
}

void ms_uyu(int ms)
{
    if (ms <= 0)
        return;
    struct timespec istek = { ms / 1000, (long)(ms % 1000) * 1000000L };
    struct timespec kalan;
    /* Sinyal yüzünden erken uyanırsa kalan süre kadar tekrar uyuyor */
    while (nanosleep(&istek, &kalan) == -1 && errno == EINTR)
        istek = kalan;
}

void log_ayarla(FILE *hedef, int seviye, int ayrinti_suresi)
{
    log_hedef = hedef;
    log_seviye = seviye;
    log_ayrinti_sn = ayrinti_suresi;
}

int log_acik_mi(int seviye)
{
    if (seviye > log_seviye)
        return 0;
    /* Özet her zaman açık, ayrıntılar sadece belirlenen süre boyunca */
    if (seviye > LOG_OZET && log_ayrinti_sn > 0 && gecen_ms() > log_ayrinti_sn * 1000.0)
        return 0;
    return 1;
}

void log_yaz(int seviye, const char *bicim, ...)
{
    if (!log_acik_mi(seviye))
        return;

    /*
     * Log dosyası varsa her şeyi dosyaya yazıyorum, özet mesajları terminale de.
     * Böylece terminal okunabilir kalıyor, ayrıntılar dosyada duruyor.
     * Dosya yoksa her şey terminale gidiyor.
     */
    char satir[1024];
    va_list args;
    va_start(args, bicim);
    vsnprintf(satir, sizeof(satir), bicim, args);
    va_end(args);

    double zaman = gecen_ms();
    pthread_mutex_lock(&log_kilidi);              /* aynı anda tek bir thread yazsın */
    if (log_hedef) {
        fprintf(log_hedef, "[%10.3f ms] %s\n", zaman, satir);
        if (seviye == LOG_OZET)
            fprintf(stdout, "[%10.3f ms] %s\n", zaman, satir);
    } else {
        fprintf(stdout, "[%10.3f ms] %s\n", zaman, satir);
    }
    pthread_mutex_unlock(&log_kilidi);
}

void log_kapat(void)
{
    if (log_hedef && log_hedef != stdout) {
        fclose(log_hedef);
        log_hedef = NULL;
    }
}
