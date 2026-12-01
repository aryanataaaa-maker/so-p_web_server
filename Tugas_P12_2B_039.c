// Nama      : Arya Nata Adidjaya
// NIM       : 251524039
// Kelas     : 2B D4
// Deskripsi : Simple web server menggunakan bahasa C

#include <sys/socket.h> // Fungsi socket: socket(), bind(), listen(), accept(), dll.
#include <netinet/in.h> // Struktur alamat IPv4 dan fungsi konversi network byte order.
#include <unistd.h>     // Fungsi sistem: read(), write(), close(), fork(), sleep(), dll.
#include <stdio.h>      // Fungsi input/output standar dan sscanf().
#include <stdlib.h>     // Fungsi utilitas standar dan exit().
#include <string.h>     // Fungsi penanganan string.
#include <arpa/inet.h>  // Konversi dan manipulasi alamat IP.
#include <sys/wait.h>   // waitpid() dan konstanta WNOHANG.
#include <signal.h>     // sigaction(), sigprocmask(), sigsuspend() untuk menangani SIGCHLD.
#include <errno.h>      // Variabel errno, dijaga saat handler berjalan.

#define DELAY_SIMULASI 5  // detik; hanya untuk simulasi agar slot tidak cepat kosong

int server_fd;
struct sockaddr_in server_addr;

// Batas jumlah child aktif (n) dan penghitungnya.
// volatile sig_atomic_t karena nilainya diubah oleh handler SIGCHLD.
int n = 5;
volatile sig_atomic_t aktif = 0;

// Handler SIGCHLD: dipanggil setiap kali ada child yang selesai.
// Semua child yang sudah selesai langsung dibersihkan agar tidak menjadi zombie.
void tangani_sigchld(int sig) {
    (void)sig;
    int errno_lama = errno;               // jaga errno agar tidak mengganggu accept()
    while (waitpid(-1, NULL, WNOHANG) > 0)
        aktif--;                          // satu child selesai, satu slot kosong
    errno = errno_lama;
}

int main() {
    // 1. Membuat socket TCP untuk IPv4.
    if ((server_fd = socket(AF_INET, SOCK_STREAM, 0)) < 0) {
        perror("socket gagal");
        exit(EXIT_FAILURE);
    } else {
        printf("Socket berhasil dibuat!\n");
    }

    // 2. Mengaitkan socket dengan alamat IP dan port.
    server_addr.sin_family = AF_INET;
    server_addr.sin_addr.s_addr = INADDR_ANY;
    server_addr.sin_port = htons(8080);

    if (bind(server_fd,
             (struct sockaddr *)&server_addr,
             sizeof(server_addr)) < 0) {
        perror("bind gagal");
        exit(EXIT_FAILURE);
    }

    // 3. Menunggu koneksi masuk dengan antrean maksimal 10.
    if (listen(server_fd, 10) < 0) {
        perror("listen gagal");
        exit(EXIT_FAILURE);
    }
    printf("Sukses mendengar lewat port 8080\n");
    printf("Parent PID %d\n", getpid());

    // Pasang handler SIGCHLD.
    struct sigaction sa;
    sa.sa_handler = tangani_sigchld;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = SA_RESTART;             // accept() dilanjutkan otomatis setelah sinyal
    sigaction(SIGCHLD, &sa, NULL);

    // Set sinyal yang diblok saat memeriksa atau mengubah aktif.
    sigset_t blok, kosong;
    sigemptyset(&blok);
    sigaddset(&blok, SIGCHLD);
    sigemptyset(&kosong);                 // mask kosong: tidak ada yang diblok

    // 4. Menerima dan memproses koneksi secara terus-menerus.
    while (1) {
        // a) Tunggu sampai ada slot kosong (aktif < n).
        //    SIGCHLD diblok saat memeriksa, lalu sigsuspend() melepas blokir
        //    dan tidur secara atomik, sehingga sinyal tidak bisa hilang di celah itu.
        sigprocmask(SIG_BLOCK, &blok, NULL);
        if (aktif >= n)
            printf("Slot penuh (%d/%d), menunggu child selesai...\n", aktif, n);
        while (aktif >= n)
            sigsuspend(&kosong);
        sigprocmask(SIG_UNBLOCK, &blok, NULL);

        printf("aktif = %d\n", aktif);

        // b) Terima satu klien. SIGCHLD tidak diblok di sini,
        //    jadi handler bisa membersihkan child yang selesai kapan saja.
        struct sockaddr_in client_addr;
        socklen_t client_len = sizeof(client_addr);
        int client_fd = accept(server_fd, (struct sockaddr *)&client_addr, &client_len);
        if (client_fd < 0) {
            perror("accept gagal");
            continue;
        }

        // c) Buat child. SIGCHLD diblok agar handler tidak mengurangi aktif
        //    sebelum parent sempat menaikkannya.
        sigprocmask(SIG_BLOCK, &blok, NULL);
        fflush(stdout);                   // cegah output tertunda ikut tercetak ganda di child
        pid_t pid = fork();
        if (pid < 0) {
            perror("fork gagal");
            sigprocmask(SIG_UNBLOCK, &blok, NULL);
            close(client_fd);
            continue;
        }

        if (pid == 0) {
            // ===== CHILD: melayani satu klien =====
            sigprocmask(SIG_UNBLOCK, &blok, NULL);  // child memakai sinyal normal
            close(server_fd);                        // child tidak perlu listening socket

            printf("Child PID %d mulai melayani\n", getpid());
            sleep(DELAY_SIMULASI);                   // simulasi pemrosesan yang lama

            // 5. Penanganan request dari klien.
            char method[8];
            char path[256];
            char buffer[1024];
            ssize_t baca = read(client_fd, buffer, sizeof(buffer) - 1);

            if (baca > 0) {
                buffer[baca] = '\0';
                printf("Child PID %d menerima request\n", getpid());
            } else {
                close(client_fd);
                exit(0);
            }

            int jumlah_berhasil = sscanf(buffer, "%7s %255s", method, path);
            if (jumlah_berhasil < 2) {
                close(client_fd);
                exit(0);
            }

            // 6. Menentukan respons berdasarkan URL.
            const char *response;
            if (strcmp(path, "/") == 0) {
                response = "HTTP/1.1 200 OK\r\n"
                           "Content-Type: text/html; charset=UTF-8\r\n"
                           "\r\n"
                           "<html><body><h1>Halaman Utama</h1><p>Halo dari server C!</p><a href='/tentang'>Ke Tentang</a></body></html>";
            } else if (strcmp(path, "/tentang") == 0) {
                response = "HTTP/1.1 200 OK\r\n"
                           "Content-Type: text/html; charset=UTF-8\r\n"
                           "\r\n"
                           "<html><body><h1>Halaman Tentang</h1><p>Web server sederhana bahasa C.</p><a href='/'>Kembali</a></body></html>";
            } else {
                response = "HTTP/1.1 404 Not Found\r\n"
                           "Content-Type: text/html; charset=UTF-8\r\n"
                           "\r\n"
                           "<html><body><h1>404 Not Found</h1><p>Halaman tidak ditemukan.</p></body></html>";
            }

            // 7. Mengirim respons lalu menutup koneksi klien.
            write(client_fd, response, strlen(response));
            close(client_fd);
            exit(0);                         // child selesai, tidak kembali ke loop
        }

        // ===== PARENT: hanya mencatat child baru =====
        aktif++;                             // child benar-benar ada, baru dihitung
        sigprocmask(SIG_UNBLOCK, &blok, NULL);
        close(client_fd);                    // klien sudah ditangani child
    }
}

/*
Catatan:

a. Program ini ditulis untuk OS Linux, misalnya Arch Linux.
b. fd berarti file descriptor. Pada Linux, socket diperlakukan seperti file.
   socket() mengembalikan integer sebagai nomor descriptor, yang dipakai
   oleh bind(), listen(), accept(), close(), dll.
c. struct sockaddr_in menyimpan alamat IPv4: address family, alamat IP, dan port.
d. Respons HTTP harus memisahkan header dan body dengan baris kosong (\r\n\r\n)
   agar browser dapat mengenali dan merender konten HTML dengan benar.
e. Zombie dibersihkan oleh handler SIGCHLD segera setelah child selesai, sehingga
   tidak ada proses <defunct> yang menumpuk.
f. Batas n dijaga dengan sigsuspend(): parent tidak menerima klien baru
   sebelum ada slot kosong, dan klien tersebut tetap menunggu di antrean listen().
g. SIGCHLD diblok hanya saat memeriksa slot dan saat fork() + aktif++, agar
   handler tidak mengubah aktif di tengah operasi tersebut.
*/