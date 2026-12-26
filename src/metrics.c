/*
 * metrics.c
 *
 * Sayaçları toplayıp raporu yazıyorum. Raporu log_yaz(LOG_OZET, ...) ile
 * yazdığım için hem terminalde hem de (verildiyse) log dosyasında çıkıyor.
 */
#include "metrics.h"
#include "common/utils.h"

#include <sys/resource.h>
#include <unistd.h>

/* Şu an bloke olan (bir şey bekleyen) thread sayısı */
static int bloke_sayisi(Sistem *sis)
{
    int n = 0;
    pthread_mutex_lock(&sis->graf_kilidi);
    for (int i = 0; i < sis->ip_sayisi; i++) {
        IpDurumu d = sis->ip[i].durum;
        if (d == DURUM_KILIT_BEKLIYOR || d == DURUM_DOLU_BEKLIYOR || d == DURUM_BOS_BEKLIYOR)
            n++;
    }
    pthread_mutex_unlock(&sis->graf_kilidi);
    return n;
}

void durum_satiri_yaz(Sistem *sis)
{
    long uretilen = 0, tuketilen = 0;
    for (int i = 0; i < sis->ip_sayisi; i++) {
        if (sis->ip[i].ayar.tur == TUR_URETICI)
            uretilen += atomic_load(&sis->ip[i].uretilen);
        tuketilen += atomic_load(&sis->ip[i].tuketilen);
    }
    char tamponlar[256];
    size_t k = 0;
    tamponlar[0] = '\0';
    for (int t = 0; t < MAKS_TAMPON; t++)
        if (sis->tampon[t].dizi)
            k += (size_t)snprintf(tamponlar + k, sizeof(tamponlar) - k, " %c:%d/%d", sis->tampon[t].ad,
                                  atomic_load(&sis->tampon[t].adet), sis->tampon[t].kapasite);
    log_yaz(LOG_OZET, "Durum: üretilen %ld, tüketilen %ld, tamponlar%s, bloke %d/%d iş parçacığı, kilitlenme %d",
            uretilen, tuketilen, tamponlar, bloke_sayisi(sis), sis->ip_sayisi,
            atomic_load(&sis->kilitlenme_sayisi));
}

void rapor_yaz(Sistem *sis, double gercek_sn, const char *csv_yolu, const char *deney_adi)
{
    struct rusage ru;
    getrusage(RUSAGE_SELF, &ru);
    double cpu_sn = ru.ru_utime.tv_sec + ru.ru_utime.tv_usec / 1e6 + ru.ru_stime.tv_sec + ru.ru_stime.tv_usec / 1e6;
    long cekirdek = sysconf(_SC_NPROCESSORS_ONLN);
    if (cekirdek < 1)
        cekirdek = 1;

    long top_cikan = 0;                     /* son tüketicilerin tükettiği, yani sistemden çıkan öğe */
    long top_uretilen = 0, top_tuketilen = 0, top_atilan = 0, top_geri = 0, top_alma = 0, top_cekisme = 0;
    long long top_kilit_ns = 0, top_bloke_ns = 0;

    log_yaz(LOG_OZET, "==================== ÇALIŞMA RAPORU ====================");
    log_yaz(LOG_OZET, "Süre: %.2f sn, iş parçacığı: %d", gercek_sn, sis->ip_sayisi);
    log_yaz(LOG_OZET, "%-5s %-8s %9s %9s %6s %7s %10s %10s %10s %8s", "ID", "Tür", "Üretilen", "Tüketilen",
            "Atılan", "GeriAl", "Kilit(ms)", "Dolu(ms)", "Boş(ms)", "Bloke%");

    for (int i = 0; i < sis->ip_sayisi; i++) {
        IsParcacigi *ip = &sis->ip[i];
        long u = atomic_load(&ip->uretilen), c = atomic_load(&ip->tuketilen);
        long a = atomic_load(&ip->atilan), g = atomic_load(&ip->geri_alma);
        long long kn = atomic_load(&ip->kilit_bekleme_ns), dn = atomic_load(&ip->dolu_bekleme_ns);
        long long bn = atomic_load(&ip->bos_bekleme_ns);
        double bloke_yuzde = 100.0 * (kn + dn + bn) / (gercek_sn * 1e9);
        if (bloke_yuzde > 100.0)             /* kapanırken birkaç ms taşabiliyor, %100'de kesiyorum */
            bloke_yuzde = 100.0;

        if (ip->ayar.tur == TUR_URETICI)
            top_uretilen += u;
        top_tuketilen += c;
        if (ip->ayar.tur == TUR_TUKETICI && ip->ayar.cikti < 0)
            top_cikan += c;
        top_atilan += a;
        top_geri += g;
        top_alma += atomic_load(&ip->kilit_alma);
        top_cekisme += atomic_load(&ip->cekisme);
        top_kilit_ns += kn;
        top_bloke_ns += kn + dn + bn;

        log_yaz(LOG_OZET, "%-5s %-8s %9ld %9ld %6ld %7ld %10.1f %10.1f %10.1f %7.1f%%", ip->ayar.id,
                ip->ayar.tur == TUR_URETICI ? "üretici" : (ip->ayar.cikti >= 0 ? "aktarıcı" : "tüketici"),
                u, c, a, g, kn / 1e6, dn / 1e6, bn / 1e6, bloke_yuzde);
    }

    log_yaz(LOG_OZET, "--- Tamponlar ---");
    long top_cikarilan = 0;
    long long top_oge_ns = 0;
    for (int t = 0; t < MAKS_TAMPON; t++) {
        Tampon *tp = &sis->tampon[t];
        if (!tp->dizi)
            continue;
        long cik = atomic_load(&tp->cikarilan), alma = atomic_load(&tp->kilit_alma), cek = atomic_load(&tp->cekisme);
        long long on = atomic_load(&tp->oge_bekleme_ns);
        top_cikarilan += cik;
        top_oge_ns += on;
        log_yaz(LOG_OZET, "Tampon %c: eklenen %ld, çıkarılan %ld, son doluluk %d/%d, en yüksek %d, "
                          "ort. öğe bekleme %.2f ms, kilit çekişmesi %ld/%ld (%%%.1f)",
                tp->ad, atomic_load(&tp->eklenen), cik, atomic_load(&tp->adet), tp->kapasite,
                atomic_load(&tp->en_yuksek_doluluk), cik ? on / 1e6 / cik : 0.0, cek, alma,
                alma ? 100.0 * cek / alma : 0.0);
    }

    int kilitlenme = atomic_load(&sis->kilitlenme_sayisi);
    double verim = top_tuketilen / gercek_sn;
    double ort_oge_ms = top_cikarilan ? top_oge_ns / 1e6 / top_cikarilan : 0.0;
    double ort_kilit_ms = top_alma ? top_kilit_ns / 1e6 / top_alma : 0.0;
    double ort_bloke_yuzde = 100.0 * top_bloke_ns / (gercek_sn * 1e9 * sis->ip_sayisi);
    if (ort_bloke_yuzde > 100.0)
        ort_bloke_yuzde = 100.0;
    double cekisme_yuzde = top_alma ? 100.0 * top_cekisme / top_alma : 0.0;
    double cpu_yuzde = 100.0 * cpu_sn / gercek_sn;
    double kilitlenme_dk = kilitlenme / (gercek_sn / 60.0);

    log_yaz(LOG_OZET, "--- Özet metrikler ---");
    log_yaz(LOG_OZET, "Verim (throughput)           : %.1f tüketim/sn (üretim %.1f öğe/sn, sistemden çıkış %.1f öğe/sn)",
            verim, top_uretilen / gercek_sn, top_cikan / gercek_sn);
    log_yaz(LOG_OZET, "Ortalama öğe bekleme süresi  : %.2f ms (öğenin tamponda kaldığı süre)", ort_oge_ms);
    log_yaz(LOG_OZET, "Ortalama kilit bekleme süresi: %.3f ms (kilit alma başına)", ort_kilit_ms);
    log_yaz(LOG_OZET, "Ortalama bloke olma oranı    : %%%.1f (iş parçacığı başına süre içinde)", ort_bloke_yuzde);
    log_yaz(LOG_OZET, "Kilit çekişmesi              : %%%.1f (%ld / %ld kilit alma beklemeli)", cekisme_yuzde, top_cekisme, top_alma);
    log_yaz(LOG_OZET, "Kilitlenme sayısı / sıklığı  : %d (%.2f / dk), geri alma %ld, atılan öğe %ld",
            kilitlenme, kilitlenme_dk, top_geri, top_atilan);
    if (kilitlenme)
        log_yaz(LOG_OZET, "Ortalama tespit gecikmesi    : %.1f ms (kilitlenmenin oluşmasından tespitine)",
                atomic_load(&sis->kilitlenme_cozum_ns) / 1e6 / kilitlenme);
    log_yaz(LOG_OZET, "CPU kullanımı                : %%%.1f (tek çekirdek; %ld çekirdeğe göre %%%.1f)",
            cpu_yuzde, cekirdek, cpu_yuzde / cekirdek);
    log_yaz(LOG_OZET, "========================================================");

    if (csv_yolu) {
        FILE *f = fopen(csv_yolu, "a");
        if (!f) {
            perror(csv_yolu);
            return;
        }
        fseek(f, 0, SEEK_END);
        if (ftell(f) == 0)
            fprintf(f, "deney,sure_sn,is_parcacigi,uretilen,tuketilen,cikan,verim_sn,ort_oge_bekleme_ms,"
                       "ort_kilit_bekleme_ms,ort_bloke_yuzde,cekisme_yuzde,kilitlenme,kilitlenme_dk,"
                       "geri_alma,atilan,cpu_yuzde\n");
        fprintf(f, "%s,%.2f,%d,%ld,%ld,%ld,%.2f,%.3f,%.4f,%.2f,%.2f,%d,%.2f,%ld,%ld,%.2f\n", deney_adi ? deney_adi : "-",
                gercek_sn, sis->ip_sayisi, top_uretilen, top_tuketilen, top_cikan, verim, ort_oge_ms, ort_kilit_ms, ort_bloke_yuzde,
                cekisme_yuzde, kilitlenme, kilitlenme_dk, top_geri, top_atilan, cpu_yuzde);
        fclose(f);
    }
}
