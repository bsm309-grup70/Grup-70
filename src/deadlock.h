/*
 * deadlock.h
 *
 * Kilitlenme (deadlock) ile ilgili iki kısım var:
 *
 * 1) Statik analiz: program başlarken sadece config'e bakıyorum.
 *      - Tampon bağımlılık grafiği: X'ten alıp Y'ye koyan bir tüketici varsa X -> Y.
 *        Bu grafikte döngü varsa (A -> B -> A gibi) uyarı veriyorum.
 *      - Kilit sırası grafiği (iç içe kilit modunda): X'i tutarken Y'yi isteyen
 *        thread varsa X -> Y. Burada döngü olması kilitlerin ters sırada
 *        alındığı, yani kilitlenme olabileceği anlamına geliyor.
 *
 * 2) Çalışırken izleme: ayrı bir izleyici thread belli aralıklarla bütün
 *    thread'lerin durumunu okuyup bekleme grafiği (wait-for graph) kuruyor:
 *        - T, X kilidini bekliyor ve X'i U tutuyor  =>  T -> U
 *        - T, X'te yer bekliyor                      =>  T -> X'in tüketicileri
 *        - T, X'te öğe bekliyor                      =>  T -> X'in üreticileri
 *    İlk başta sadece döngü arıyordum ama şu sorun çıktı: kilit beklemesinde
 *    tek bir sahip var, tampon beklemesinde ise tüketicilerden HERHANGİ biri
 *    yer açabilir. Döngü olsa bile dışarıdan biri kurtarabiliyor. Bu yüzden
 *    graf indirgeme (graph reduction) kullandım: ilerleyebilen thread'leri
 *    işaretliyorum, onları bekleyenler de ilerleyebilir sayılıyor. Hiç
 *    işaretlenemeyenler kilitlenmiş grup oluyor.
 *    Aynı grup arka arkaya iki kontrolde görülürse kilitlenme kesin sayılıyor,
 *    döngü ekrana yazılıyor ve bir kurban seçilip iptal ediliyor.
 *    Uzun süre bloke kalan thread'leri de ayrıca logluyorum.
 */
#ifndef DEADLOCK_H
#define DEADLOCK_H

#include "system.h"

/* Config'e bakıp döngüsel bağımlılık ve kilit sırası analizini yazdırır. */
void statik_analiz(const Sistem *sis);

/* İzleyici thread'in başlangıç fonksiyonu (pthread_create'e veriyorum). */
void *kilitlenme_izleyici(void *arg);

#endif /* DEADLOCK_H */
