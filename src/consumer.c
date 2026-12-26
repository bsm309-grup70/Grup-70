/*
 * consumer.c
 *
 * Tüketici thread. İki şekilde çalışabiliyor:
 *
 * A) Normal mod (varsayılan):
 *      girdi kilidini al, boşsa bekle, öğeyi çıkar, girdi kilidini bırak,
 *      işlem süresi kadar uyu (hesaplamayı taklit ediyor),
 *      çıktı tamponu varsa: çıktı kilidini al, doluysa bekle, ekle, bırak.
 *    Aynı anda en fazla bir kilit tutuyorum, bu yüzden kilit sırası sorunu çıkmıyor.
 *
 * B) İç içe kilit modu (ic_ice_kilit:1, sadece çıktısı olan tüketicilerde):
 *      girdi kilidini al, öğeyi çıkar, kilidi BIRAKMADAN işle,
 *      çıktı kilidini de al, ekle, önce çıktıyı sonra girdiyi bırak.
 *    "A>C1>B" ile "B>C2>A" aynı anda çalışınca kilitler ters sırada alınıyor:
 *      C1: önce A sonra B      C2: önce B sonra A
 *    İkisi de birer kilit tutup diğerininkini bekleyince döngüsel bekleme
 *    (circular wait) oluşuyor, yani kilitlenme. Deney 3'te bunu bilerek yaptık.
 *    İzleyici kilitlenmeyi bulunca bir kurban seçiyor. Kurban yaptığı işi geri
 *    alıyor (öğeyi girdi tamponunun başına geri koyuyor), kilidini bırakıyor,
 *    rastgele kısa bir süre bekleyip tekrar deniyor.
 */
#include "worker.h"
#include "buffer.h"
#include "sync.h"
#include "common/utils.h"

#include <stdlib.h>

/* Normal mod: elimdeki öğeyi çıktı tamponuna ekliyorum (bu noktada hiç kilit tutmuyorum). */
static int ciktiya_ekle(IsParcacigi *ip, Tampon *cikti, Oge oge)
{
    int r = izlenen_kilit_al(ip, cikti);
    if (r != SONUC_TAMAM)
        return r;

    r = tampon_yer_bekle(ip, cikti);
    if (r != SONUC_TAMAM) {
        izlenen_kilit_birak(ip, cikti);
        return r;
    }

    tampon_ekle_kilitli(cikti, oge);
    int doluluk = atomic_load(&cikti->adet);
    izlenen_kilit_birak(ip, cikti);

    atomic_fetch_add(&ip->uretilen, 1);
    log_yaz(LOG_OLAY, "%s aktardı: #%ld -> %c [%d/%d]", ip->ayar.id, oge.no, cikti->ad,
            doluluk, cikti->kapasite);
    return SONUC_TAMAM;
}

/* Kurban seçilince tekrar denemeden önce rastgele biraz bekliyorum.
 * Hepsi aynı anda tekrar denerse aynı kilitlenme hemen yine oluşuyordu. */
static void geri_cekil(IsParcacigi *ip)
{
    atomic_store(&ip->iptal, 0);
    kesilebilir_uyu(ip, 1 + rand_r(&ip->rastgele) % (ip->ayar.sure_ms + 10));
}

/* Normal modda tek bir tüketim adımı */
static int normal_adim(IsParcacigi *ip, Tampon *girdi, Tampon *cikti)
{
    int r = izlenen_kilit_al(ip, girdi);
    if (r == SONUC_IPTAL) {
        geri_cekil(ip);
        return SONUC_TAMAM;
    }
    if (r != SONUC_TAMAM)
        return r;

    r = tampon_oge_bekle(ip, girdi);
    if (r != SONUC_TAMAM) {
        izlenen_kilit_birak(ip, girdi);
        if (r == SONUC_IPTAL) {
            geri_cekil(ip);
            return SONUC_TAMAM;
        }
        return r;
    }

    Oge oge = tampon_cikar_kilitli(girdi);
    int doluluk = atomic_load(&girdi->adet);
    izlenen_kilit_birak(ip, girdi);                 /* kritik bölge burada bitiyor */

    atomic_fetch_add(&ip->tuketilen, 1);
    log_yaz(LOG_OLAY, "%s tüketti: #%ld (değer %d) <- %c [%d/%d]", ip->ayar.id, oge.no,
            oge.deger, girdi->ad, doluluk, girdi->kapasite);

    kesilebilir_uyu(ip, ip->ayar.sure_ms);          /* işlem süresi, kilit dışında */

    if (cikti) {
        oge.deger = (oge.deger * 7 + 3) % 1000;     /* öğeyi "işlemiş" olmak için değeri değiştiriyorum */
        r = ciktiya_ekle(ip, cikti, oge);
        if (r == SONUC_IPTAL) {
            /* Kurban seçildim: elimdeki öğeyi atınca döngüsel bekleme kırılıyor */
            atomic_fetch_add(&ip->atilan, 1);
            log_yaz(LOG_OLAY, "%s, #%ld numaralı öğeyi attı (kurban)", ip->ayar.id, oge.no);
            geri_cekil(ip);
            return SONUC_TAMAM;
        }
        return r;
    }
    return SONUC_TAMAM;
}

/* İç içe kilit modunda bir aktarım adımı (girdi kilidini tutarken çıktı kilidini istiyorum) */
static int ic_ice_adim(IsParcacigi *ip, Tampon *girdi, Tampon *cikti)
{
    int r = izlenen_kilit_al(ip, girdi);
    if (r == SONUC_IPTAL) {
        geri_cekil(ip);
        return SONUC_TAMAM;
    }
    if (r != SONUC_TAMAM)
        return r;

    r = tampon_oge_bekle(ip, girdi);
    if (r != SONUC_TAMAM) {
        izlenen_kilit_birak(ip, girdi);
        if (r == SONUC_IPTAL) {
            geri_cekil(ip);
            return SONUC_TAMAM;
        }
        return r;
    }

    Oge oge = tampon_cikar_kilitli(girdi);
    log_yaz(LOG_OLAY, "%s, #%ld öğesini %c'den aldı; %c kilidini tutarak işliyor",
            ip->ayar.id, oge.no, girdi->ad, girdi->ad);

    kesilebilir_uyu(ip, ip->ayar.sure_ms);          /* kilit elimdeyken işlem yapıyorum, bilerek kötü tasarım */

    r = izlenen_kilit_al(ip, cikti);                /* ikinci kilit: ters sıra tam burada oluşuyor */
    if (r == SONUC_TAMAM) {
        r = tampon_yer_bekle(ip, cikti);
        if (r != SONUC_TAMAM)
            izlenen_kilit_birak(ip, cikti);
    }

    if (r != SONUC_TAMAM) {
        /* Geri alma (rollback): öğeyi girdi tamponuna geri koyup kilidi bırakıyorum, öğe kaybolmuyor */
        tampon_basa_geri_koy_kilitli(girdi, oge);
        izlenen_kilit_birak(ip, girdi);
        if (r == SONUC_DURDUR)
            return r;
        atomic_fetch_add(&ip->geri_alma, 1);
        log_yaz(LOG_OLAY, "%s işlemi geri aldı: #%ld tekrar %c tamponunda, %c kilidi bırakıldı",
                ip->ayar.id, oge.no, girdi->ad, girdi->ad);
        geri_cekil(ip);
        return SONUC_TAMAM;
    }

    oge.deger = (oge.deger * 7 + 3) % 1000;
    tampon_ekle_kilitli(cikti, oge);
    int d_cikti = atomic_load(&cikti->adet);
    izlenen_kilit_birak(ip, cikti);
    izlenen_kilit_birak(ip, girdi);

    atomic_fetch_add(&ip->tuketilen, 1);
    atomic_fetch_add(&ip->uretilen, 1);
    log_yaz(LOG_OLAY, "%s aktardı: #%ld %c -> %c [%d/%d]", ip->ayar.id, oge.no, girdi->ad,
            cikti->ad, d_cikti, cikti->kapasite);
    return SONUC_TAMAM;
}

void *tuketici_calis(void *arg)
{
    IsParcacigi *ip = (IsParcacigi *)arg;
    Sistem *sis = ip->sis;
    Tampon *girdi = &sis->tampon[ip->ayar.girdi];
    Tampon *cikti = ip->ayar.cikti >= 0 ? &sis->tampon[ip->ayar.cikti] : NULL;
    int ic_ice = sis->ayar.ic_ice_kilit && cikti != NULL;

    if (cikti)
        log_yaz(LOG_OLAY, "%s başladı (tüketici, %c -> %c, %d ms işlem%s)", ip->ayar.id, girdi->ad,
                cikti->ad, ip->ayar.sure_ms, ic_ice ? ", iç içe kilit" : "");
    else
        log_yaz(LOG_OLAY, "%s başladı (tüketici, %c'den, %d ms işlem)", ip->ayar.id, girdi->ad,
                ip->ayar.sure_ms);

    while (!atomic_load(&sis->durdur)) {
        int r = ic_ice ? ic_ice_adim(ip, girdi, cikti) : normal_adim(ip, girdi, cikti);
        if (r == SONUC_DURDUR)
            break;
    }

    durum_ayarla(ip, DURUM_BITTI, -1);
    log_yaz(LOG_OLAY, "%s sonlandı", ip->ayar.id);
    return NULL;
}
