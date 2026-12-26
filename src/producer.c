/*
 * producer.c
 *
 * Üretici thread. Süre dolana kadar şu döngüyü yapıyor:
 *   1. Üretim aralığı kadar uyu
 *   2. Rastgele bir sayı üret
 *   3. Hedef tamponun kilidini al            (karşılıklı dışlama)
 *   4. Tampon doluysa yer açılana kadar bekle (koşul değişkeni)
 *   5. Öğeyi ekle ve kilidi bırak
 *
 * Kritik bölge sadece 3-5 arası. Uyumayı bilerek kilidin dışında yapıyorum,
 * yoksa üretici uyurken tüketiciler tampona hiç erişemezdi.
 */
#include "worker.h"
#include "buffer.h"
#include "sync.h"
#include "common/utils.h"

#include <stdlib.h>

void *uretici_calis(void *arg)
{
    IsParcacigi *ip = (IsParcacigi *)arg;
    Sistem *sis = ip->sis;
    Tampon *hedef = &sis->tampon[ip->ayar.cikti];

    log_yaz(LOG_OLAY, "%s başladı (üretici, %c tamponuna, %d ms aralıkla)",
            ip->ayar.id, hedef->ad, ip->ayar.sure_ms);

    while (!atomic_load(&sis->durdur)) {
        /* 1. Üretim aralığı kadar bekliyorum */
        kesilebilir_uyu(ip, ip->ayar.sure_ms);
        if (atomic_load(&sis->durdur))
            break;

        /* 2. Yeni öğeyi hazırlıyorum, numarasını atomik sayaçtan alıyorum */
        Oge oge;
        oge.no = atomic_fetch_add(&sis->oge_sayaci, 1) + 1;
        oge.deger = rand_r(&ip->rastgele) % 1000;
        oge.eklenme_ns = 0;
        oge.cikarma_ns = 0;

        /* 3. Tamponun kilidini alıyorum */
        int r = izlenen_kilit_al(ip, hedef);
        if (r == SONUC_DURDUR)
            break;
        if (r == SONUC_IPTAL) {                 /* kurban seçildim ama elimde kilit yok, öğeyi atmam yeterli */
            atomic_store(&ip->iptal, 0);
            atomic_fetch_add(&ip->atilan, 1);
            continue;
        }

        /* 4. Tampon doluysa bekliyorum (beklerken mutex geçici olarak bırakılıyor) */
        r = tampon_yer_bekle(ip, hedef);
        if (r != SONUC_TAMAM) {
            izlenen_kilit_birak(ip, hedef);
            if (r == SONUC_DURDUR)
                break;
            atomic_store(&ip->iptal, 0);        /* kurban: öğeyi atıp döngüye devam ediyorum */
            atomic_fetch_add(&ip->atilan, 1);
            log_yaz(LOG_OLAY, "%s, #%ld numaralı öğeyi attı (kurban)", ip->ayar.id, oge.no);
            continue;
        }

        /* 5. Ekleyip kilidi bırakıyorum (doluluğu kilit elimdeyken okuyorum) */
        tampon_ekle_kilitli(hedef, oge);
        int doluluk = atomic_load(&hedef->adet);
        izlenen_kilit_birak(ip, hedef);

        atomic_fetch_add(&ip->uretilen, 1);
        log_yaz(LOG_OLAY, "%s üretti: #%ld (değer %d) -> %c [%d/%d]",
                ip->ayar.id, oge.no, oge.deger, hedef->ad, doluluk, hedef->kapasite);
    }

    durum_ayarla(ip, DURUM_BITTI, -1);
    log_yaz(LOG_OLAY, "%s sonlandı", ip->ayar.id);
    return NULL;
}
