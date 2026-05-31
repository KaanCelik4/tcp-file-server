# Cok Istemcili TCP Dosya Sunucusu

## Amac
C ve POSIX/Linux API kullanilarak gelistirilmis cok istemcili TCP dosya
sunucusudur. Istemciler LIST, GET, PUT komutlariyla dosya islemleri yapar.
Her istemci baglantisi ayri bir thread ile esszamanli islenir.

## Tasarim
- server.h : Sabitler, struct, prototip bildirimleri
- server.c : Sunucu ana mantigi (socket, thread, komutlar)
- client.c : Interaktif komut satiri istemcisi
- Makefile  : Derleme kurallari

Mimari: accept() -> pthread_create() -> client_handler()
Her istemci icin ayri thread olusturulur (thread-per-client).

## Kullanilan Sistem Programlama Kavramlari
- Thread    : pthread_create(), pthread_detach() ile thread-per-client
- Mutex     : log_mutex ile esszamanli log yazimi korunur
- TCP Socket: socket(), bind(), listen(), accept(), connect()
- Dosya I/O : open(), read(), write(), stat(), opendir()
- Sinyal    : signal(SIGPIPE, SIG_IGN) kopuk baglanti korunmasi
- Loglama   : Zaman damgali konsol + server.log dosyasi
- Guvenlik  : is_path_safe() ile path traversal engeli

## Calistirma Adimlari
1. Derleme:
   make

2. Sunucuyu baslat:
   ./server 8080

3. Istemciyi bagla (yeni terminal):
   ./client 127.0.0.1 8080

4. Komutlar:
   LIST          - sunucudaki dosyalari listele
   PUT <dosya>   - dosyayi sunucuya yukle
   GET <dosya>   - sunucudan dosyayi indir
   QUIT          - baglantiyi kapat

## Testler
1. Temel test : LIST, PUT, GET, QUIT
2. Guvenlik   : GET ../passwd -> 403 FORBIDDEN
3. Hata testi : GET olmayan_dosya -> 404 NOT FOUND
4. Coklu istemci: iki terminal ayni anda baglanabilir

## Performans Degerlendirmesi
GET/PUT islemlerinde sure ve KB/s olcumu yapilir (clock() ile).
Ornek: 'client.c' indirildi: 5897 bytes, 19654.6 KB/s
Thread sayisi arttikca mutex kilit suresi artabilir.
Dosya I/O disk hizi ile sinirlidir.

## Karsilasilan Problemler
- SIGPIPE crash    : signal(SIGPIPE,SIG_IGN) ile cozuldu
- Log yarisma durumu: pthread_mutex_t ile cozuldu
- Path traversal   : is_path_safe() ile engellendi
- Thread kaynak sizintisi: pthread_detach() ile cozuldu
- va_list cift kullanim: va_copy() ile cozuldu
