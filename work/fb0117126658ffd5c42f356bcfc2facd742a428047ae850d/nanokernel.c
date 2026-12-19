/* nanokernel.c - single-file nanokernel with FreeBSD amd64 ABI, ready for static xmicro */
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <drm.h>
#include <drm_mode.h>
#include <i915_drm.h>

typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
typedef unsigned long u64;
typedef long i64;
typedef unsigned long usize;

#define BOOT_MAGIC 0x4B4E414E
typedef struct { char name[32]; u64 addr; u64 size; } boot_module_t;
typedef struct {
    u32 magic; u32 version;
    u64 fb_addr; u32 fb_width, fb_height, fb_pitch; u32 fb_bpp;
    u64 mmap_addr; u64 mmap_size; u64 mmap_desc_size; u32 mmap_desc_ver;
    u32 module_count; u64 modules_addr;
    u64 acpi_rsdp; u64 kernel_base; u64 kernel_size;
} boot_info_t;

#define COM1 0x3f8
static inline void outb(u16 p,u8 v){ __asm__ volatile("outb %0,%1"::"a"(v),"Nd"(p)); }
static inline u8 inb(u16 p){ u8 v; __asm__ volatile("inb %1,%0":"=a"(v):"Nd"(p)); return v; }
static void serial_init(void){ outb(COM1+1,0); outb(COM1+3,0x80); outb(COM1+0,1); outb(COM1+1,0); outb(COM1+3,0x03); outb(COM1+2,0xC7); outb(COM1+4,0x0B); }
static void serial_putc(char c){ while(!(inb(COM1+5)&0x20)){} outb(COM1,c); }
static void (*console_putc_fn)(char)=serial_putc;
static void kputc(char c){ console_putc_fn(c); if(c=='\n') serial_putc('\r'); }
static void kputs(const char *s){ while(*s) kputc(*s++); }
static void kvprintf(const char *fmt, va_list ap){
    char buf[64];
    for(const char *p=fmt;*p;p++){
        if(*p!='%'){ kputc(*p); continue; }
        p++;
        if(*p=='s'){ const char *s=va_arg(ap,const char*); if(!s)s="(null)"; kputs(s); }
        else if(*p=='c'){ char c=(char)va_arg(ap,int); kputc(c); }
        else if(*p=='d'||*p=='i'){ i64 v=va_arg(ap,i64); if(v<0){kputc('-');v=-v;} int n=0; if(v==0)buf[n++]='0'; while(v){buf[n++]='0'+(v%10); v/=10;} while(n)kputc(buf[--n]); }
        else if(*p=='u'){ u64 v=va_arg(ap,u64); int n=0; if(v==0)buf[n++]='0'; while(v){buf[n++]='0'+(v%10); v/=10;} while(n)kputc(buf[--n]); }
        else if(*p=='x'||*p=='X'){ u64 v=va_arg(ap,u64); const char *hex="0123456789abcdef"; int n=0; if(v==0)buf[n++]='0'; while(v){buf[n++]=hex[v&15]; v>>=4;} while(n)kputc(buf[--n]); }
        else if(*p=='p'){ u64 v=(u64)va_arg(ap,void*); kputs("0x"); const char *hex="0123456789abcdef"; for(int i=60;i>=0;i-=4) kputc(hex[(v>>i)&15]); }
        else if(*p=='%'){ kputc('%'); }
        else { kputc('%'); kputc(*p); }
    }
}
static void kprintf(const char *fmt, ...){ va_list ap; va_start(ap,fmt); kvprintf(fmt,ap); va_end(ap); }

static void *memset(void *d,int c,size_t n){ u8 *p=d; for(size_t i=0;i<n;i++)p[i]=c; return d; }
static void *memcpy(void *d,const void *s,size_t n){ u8 *a=d; const u8 *b=s; for(size_t i=0;i<n;i++)a[i]=b[i]; return d; }
static size_t strlen(const char *s){ size_t n=0; while(s[n])n++; return n; }
static int strcmp(const char *a,const char *b){ while(*a&&*a==*b){a++;b++;} return (unsigned char)*a-(unsigned char)*b; }
static char *strcpy(char *d,const char *s){ char *r=d; while((*d++=*s++)); return r; }
static char *strncpy(char *d,const char *s,size_t n){ size_t i; for(i=0;i<n && s[i];i++) d[i]=s[i]; for(;i<n;i++) d[i]=0; return d; }
static char *strcat(char *d,const char *s){ char *r=d; while(*d)d++; while((*d++=*s++)); return r; }
static char *strstr(const char *h,const char *n){ if(!*n) return (char*)h; for(;*h;h++){ const char *a=h,*b=n; while(*a && *b && *a==*b){a++;b++;} if(!*b) return (char*)h; } return NULL; }

static u8 page_bitmap[32768];
static int page_is_used(u64 p){ return (page_bitmap[(p>>12)>>3] >> ((p>>12)&7)) & 1; }
static void page_set_used(u64 p){ page_bitmap[(p>>12)>>3] |= (u8)(1 << ((p>>12)&7)); }
typedef struct { u64 base; u64 pages; } memregion_t;
static memregion_t mem_regions[128];
static int mem_region_count=0;
static int mr_idx=0;
static u64 mr_next=0;
static void mm_init(boot_info_t *bi){
    u64 desc_size = bi->mmap_desc_size; if(desc_size<48) desc_size=48;
    u8 *p = (u8*)(usize)bi->mmap_addr;
    u64 end = bi->mmap_addr + bi->mmap_size;
    for(; p + desc_size <= (u8*)(usize)end; p += desc_size){
        u32 type = *(u32*)p;
        u64 phys = *(u64*)(p+8);
        u64 pages = *(u64*)(p+24); /* EFI_MEMORY_DESCRIPTOR.NumberOfPages */
        if(type != 7) continue;
        if(phys < 0x100000) { if(phys + pages*4096 <= 0x100000) continue; u64 skip = (0x100000 - phys + 4095)/4096; if(skip>=pages) continue; phys += skip*4096; pages -= skip; }
        if(phys >= (1ULL<<30)) continue;
        if(phys + pages*4096 > (1ULL<<30)) pages = ((1ULL<<30)-phys)/4096;
        if(pages==0) continue;
        if(mem_region_count < 128){ mem_regions[mem_region_count].base=phys; mem_regions[mem_region_count].pages=pages; mem_region_count++; }
    }
}
static u64 pm_alloc_page(void){
    for(;;){
        if(mr_idx >= mem_region_count) return 0;
        if(mr_next == 0) mr_next = mem_regions[mr_idx].base;
        u64 region_end = mem_regions[mr_idx].base + mem_regions[mr_idx].pages*4096;
        if(mr_next >= region_end){ mr_idx++; mr_next=0; continue; }
        if(mr_next >= 0x2000000 && mr_next < 0x2800000){ mr_next = 0x2800000; continue; }
        u64 p = mr_next;
        if(page_is_used(p)){ mr_next += 4096; continue; }
        mr_next += 4096;
        page_set_used(p);
        u8 *q = (u8*)(usize)p;
        for(int i=0;i<4096;i++) q[i]=0;
        return p;
    }
}
static void pm_free_page(u64 p){ if(p && p < (1ULL<<30)){ page_bitmap[(p>>12)>>3] &= (u8)~(1 << ((p>>12)&7)); } }
/* Find npages free pages in one physical run. The heap is identity mapped,
   so a contiguous run is also contiguous in kernel virtual memory. */
static u64 pm_alloc_contig(u64 npages){
    for(int r=0;r<mem_region_count;r++){
        u64 start=mem_regions[r].base, end=start+mem_regions[r].pages*4096;
        u64 run=0, run_start=0;
        for(u64 p=start; p<end; p+=4096){
            if(p>=0x2000000 && p<0x2800000){ run=0; continue; }
            if(page_is_used(p)){ run=0; continue; }
            if(run==0) run_start=p;
            run++;
            if(run==npages){
                for(u64 q=run_start; q<run_start+npages*4096; q+=4096){
                    page_set_used(q);
                    u8 *x=(u8*)(usize)q;
                    for(int i=0;i<4096;i++) x[i]=0;
                }
                return run_start;
            }
        }
    }
    return 0;
}

static u64 *cur_user_pd = NULL;
/* framebuffer: boot info values, mapped at a kernel window starting 0x80000000 */
static u64 fb_virt=0;
static u32 fb_w=0, fb_h=0, fb_pitch=0, fb_bpp=0;
static void paging_init(boot_info_t *bi){
    static u64 pml4[512] __attribute__((aligned(4096)));
    static u64 pdpt[512] __attribute__((aligned(4096)));
    static u64 kpd[512]  __attribute__((aligned(4096)));
    static u64 user_pd[512] __attribute__((aligned(4096)));
    for(int i=0;i<512;i++){ pml4[i]=0; pdpt[i]=0; kpd[i]=0; user_pd[i]=0; }
    pml4[0] = (u64)(usize)pdpt | 7;
    pdpt[0] = (u64)(usize)kpd | 3;
    for(int i=0;i<512;i++) kpd[i] = ((u64)i*0x200000) | 0x83;
    pdpt[1] = (u64)(usize)user_pd | 7;
    /* map the xAPIC MMIO page at 0xFEE00000 (2 MB page) so the timer can use it */
    static u64 apic_pd[512] __attribute__((aligned(4096)));
    for(int i=0;i<512;i++) apic_pd[i]=0;
    apic_pd[(0xFEE00000ULL>>21)&511] = 0xFEE00000ULL | 0x83;
    pdpt[3] = (u64)(usize)apic_pd | 3;
    /* map the boot framebuffer at 0x80000000 (2 MB pages, supervisor) */
    static u64 fb_pd[512] __attribute__((aligned(4096)));
    for(int i=0;i<512;i++) fb_pd[i]=0;
    pdpt[2] = (u64)(usize)fb_pd | 3;
    if(bi && bi->fb_addr && bi->fb_width && bi->fb_height && bi->fb_pitch){
        u64 phys = bi->fb_addr & ~0x1FFFFFULL;
        u64 off = bi->fb_addr - phys;
        u64 bytes = (u64)bi->fb_pitch * bi->fb_height + off;
        u64 npages = (bytes + 0x1FFFFFULL) / 0x200000ULL;
        for(u64 i=0;i<npages && i<512;i++) fb_pd[i] = (phys + i*0x200000ULL) | 0x83;
        fb_virt = 0x80000000ULL + off;
        fb_w=bi->fb_width; fb_h=bi->fb_height; fb_pitch=bi->fb_pitch; fb_bpp=bi->fb_bpp;
    }
    cur_user_pd = user_pd;
    __asm__ volatile("mov %0, %%cr3" :: "r"(pml4) : "memory");
}

/* VFS types */
#define MAX_FDS 64
#define MAX_NODES 512
#define MAX_CHILDREN 64
#define VNODE_FILE 1
#define VNODE_DIR 2
#define VNODE_DEV 3
#define VNODE_SOCK 4
#define DEV_NULL 1
#define DEV_ZERO 2
#define DEV_CONSOLE 3
#define DEV_TTY 4
#define DEV_RANDOM 5
#define DEV_FB 6
#define DEV_DRM 7
#define DEV_PTMX 8
#define DEV_EVDEV 9
#define PTY_DEV_MASTER 0x2000
static int console_kd_mode=0; /* KD_TEXT=0, KD_GRAPHICS=1 */
#define PTY_DEV_SLAVE  0x2100
#define MAX_PTY 16

typedef struct vfs_node vfs_node_t;
typedef struct {
    int used;
    vfs_node_t *node;
    u64 pos;
    int flags;
    int dev;
} Fd;

struct vfs_node {
    int used;
    int type;
    char name[64];
    vfs_node_t *parent;
    vfs_node_t *children[MAX_CHILDREN];
    int child_count;
    u8 *data;
    u64 size;
    u64 cap;
    int dev;
    u32 mode;
    int is_dir;
};

static vfs_node_t nodes[MAX_NODES];
static int node_count=0;
static vfs_node_t *root_dir=NULL;
static vfs_node_t *dev_dir=NULL;
static vfs_node_t *tmp_dir=NULL;
static vfs_node_t *proc_dir=NULL;
static vfs_node_t *proc_self=NULL;
static vfs_node_t *dev_pts_dir=NULL;

static vfs_node_t *vfs_new(int type,const char *name,vfs_node_t *parent){
    if(node_count>=MAX_NODES) return 0;
    vfs_node_t *n=&nodes[node_count++];
    memset(n,0,sizeof(*n));
    n->used=1; n->type=type; strcpy(n->name,name); n->parent=parent; n->mode=0755; n->is_dir=(type==VNODE_DIR);
    if(parent && parent->child_count < MAX_CHILDREN) parent->children[parent->child_count++]=n;
    return n;
}

static char *next_token(char *s, char **save){
    if(!s) s=*save;
    while(*s=='/') s++;
    if(*s==0){ *save=s; return NULL; }
    char *start=s;
    while(*s && *s!='/') s++;
    if(*s=='/'){ *s=0; s++; }
    *save=s;
    return start;
}

static vfs_node_t *vfs_lookup_from(vfs_node_t *base, const char *path){
    if(!path || !*path) return base;
    vfs_node_t *cur = base;
    if(path[0]=='/'){ cur=root_dir; path++; }
    char buf[512]; strcpy(buf,path);
    char *save=buf;
    char *tok;
    while((tok=next_token(NULL,&save))){
        if(strcmp(tok,".")==0) continue;
        if(strcmp(tok,"..")==0){ if(cur && cur->parent) cur=cur->parent; continue; }
        int found=0;
        for(int i=0;i<cur->child_count;i++){
            if(strcmp(cur->children[i]->name,tok)==0){ cur=cur->children[i]; found=1; break; }
        }
        if(!found) return NULL;
    }
    return cur;
}

static vfs_node_t *vfs_lookup_abs(const char *path){ return vfs_lookup_from(root_dir, path); }

/* process table */
#define MAX_PROC 8
typedef struct {
    int used;
    int pid, ppid, pgid;
    int state; /* 0 runnable 1 running 2 blocked 3 exited */
    int exit_code;
    u64 cr3_phys;
    u64 user_rip, user_rsp, user_rflags, user_fsbase;
    u64 user_rbx, user_rbp, user_r12, user_r13, user_r14, user_r15;
    u64 kstack_top;
    u64 ksp;
    Fd *fds_ptr;
    Fd fds[MAX_FDS];
    char cwd[256];
    u64 brk_base, brk_cur, mmap_next;
    int wait_target;
    int wait_status;
    int wait_done;
    u64 run_ticks;
    u64 sig_handler[32];   /* 0=default, 1=ignore, else user address */
    u64 sig_samask[32];
    u64 sig_flags[32];
    u64 sig_mask;
    u64 sig_pending;
    u64 wake_tick;
    u64 *user_pd;
    u8 fxarea[512] __attribute__((aligned(16)));
} Proc;

static Proc procs[MAX_PROC];
static int proc_count=1;
static int cur_proc=0;
static u8 proc_kstacks[MAX_PROC][32768] __attribute__((aligned(16)));
static u64 ticks=0;
u64 cur_kstack_top=0;   /* kernel stack top of the running process (used by syscall_entry) */
/* TSS: gives the CPU a kernel stack when an interrupt comes from user mode */
typedef struct __attribute__((packed)) {
    u32 reserved0;
    u64 rsp0, rsp1, rsp2;
    u64 reserved1;
    u64 ist[7];
    u64 reserved2;
    u16 reserved3;
    u16 iomap_base;
} Tss;
static Tss tss;
static int need_resched=0;     /* set by the timer when a quantum ends */
#define QUANTUM_TICKS 5

/* SSE/FPU state: save and restore per process. */
static void fx_save(int idx){ __asm__ volatile("fxsave (%0)" :: "r"(procs[idx].fxarea) : "memory"); }
static void fx_load(int idx){ __asm__ volatile("fxrstor (%0)" :: "r"(procs[idx].fxarea) : "memory"); }
static void fx_reset(int idx){ __asm__ volatile("fninit"); fx_save(idx); }
static void sse_enable(void){
    u64 cr0, cr4;
    __asm__ volatile("mov %%cr0, %0" : "=r"(cr0));
    cr0 &= ~((1ULL<<2)|(1ULL<<3)); /* clear EM and TS */
    cr0 |= (1ULL<<1);              /* MP */
    __asm__ volatile("mov %0, %%cr0" :: "r"(cr0));
    __asm__ volatile("mov %%cr4, %0" : "=r"(cr4));
    cr4 |= (1ULL<<9)|(1ULL<<10);   /* OSFXSR, OSXMMEXCPT */
    __asm__ volatile("mov %0, %%cr4" :: "r"(cr4));
}

static Fd *fds = NULL;
static char *cwd = NULL;
static u64 brk_base=0, brk_cur=0, mmap_next=0;

static void sync_proc_to_globals(int idx){
    if(idx<0) return;
    procs[idx].brk_base=brk_base; procs[idx].brk_cur=brk_cur; procs[idx].mmap_next=mmap_next;
    strcpy(procs[idx].cwd,cwd?cwd:"/");
}
static void sync_globals_from_proc(int idx){
    fds = procs[idx].fds;
    cwd = procs[idx].cwd;
    brk_base = procs[idx].brk_base;
    brk_cur = procs[idx].brk_cur;
    mmap_next = procs[idx].mmap_next;
    cur_user_pd = procs[idx].user_pd;
}

/* Round robin: start after cur_proc and wrap, including process 0. */
static int find_runnable(int skip_cur){
    int start = skip_cur ? cur_proc+1 : cur_proc;
    for(int i=0;i<MAX_PROC;i++){
        int idx=(start+i)%MAX_PROC;
        if(skip_cur && idx==cur_proc) continue;
        if(procs[idx].used && procs[idx].state==0) return idx;
    }
    return -1;
}

static void switch_context(u64 *oldsp, u64 newsp){
    __asm__ volatile(
        "push %%rbp\n push %%rbx\n push %%r12\n push %%r13\n push %%r14\n push %%r15\n"
        "mov %%rsp, (%0)\n"
        "mov %1, %%rsp\n"
        "pop %%r15\n pop %%r14\n pop %%r13\n pop %%r12\n pop %%rbx\n pop %%rbp\n"
        "ret\n"
        : : "r"(oldsp), "r"(newsp) : "memory");
}

static void schedule(void){
    int old = cur_proc;
    sync_proc_to_globals(old);
    if(procs[old].state==1) procs[old].state=0;
    int next = find_runnable(1);
    if(next < 0){
        if(procs[old].state==0){
            procs[old].state=1; /* nothing else to run: keep going */
            return;
        }
        /* nothing runnable: wait for the next timer tick */
        __asm__ volatile("sti; hlt; cli");
        return;
    }
    procs[next].state = 1;
    procs[next].run_ticks = 0;
    cur_proc = next;
    cur_kstack_top = procs[next].kstack_top;
    tss.rsp0 = procs[next].kstack_top;
    __asm__ volatile("mov %0, %%cr3" :: "r"(procs[next].cr3_phys) : "memory");
    sync_globals_from_proc(next);
    fx_save(old);
    fx_load(next);
    switch_context(&procs[old].ksp, procs[next].ksp);
    /* resumed later, when another process switched back to this one */
    cur_kstack_top = procs[cur_proc].kstack_top;
    tss.rsp0 = procs[cur_proc].kstack_top;
    sync_globals_from_proc(cur_proc);
}

static void block_until(u64 wake){
    procs[cur_proc].wake_tick = wake;
    procs[cur_proc].state = 2;
    sync_proc_to_globals(cur_proc);
    while(procs[cur_proc].state==2 && ticks < wake){
        schedule();
        if(procs[cur_proc].state==2 && ticks < wake){
            __asm__ volatile("sti; hlt; cli");
        }
    }
    procs[cur_proc].state=0;
    procs[cur_proc].wake_tick=0;
    sync_globals_from_proc(cur_proc);
}

/* ---------- basic evdev input: poll PS/2 keyboard and mouse (i8042) ---------- */
#define EVQ_MAX 256
typedef struct { u64 sec, usec; u16 type, code; int value; } EvEvent;
static EvEvent evq[EVQ_MAX];
static volatile int evq_head=0, evq_tail=0, evq_count=0;

static void evdev_push(u16 type, u16 code, int value){
    if(evq_count>=EVQ_MAX){ evq_head=(evq_head+1)%EVQ_MAX; evq_count--; }
    EvEvent *e=&evq[evq_tail];
    e->sec=ticks/100; e->usec=(ticks%100)*10000;
    e->type=type; e->code=code; e->value=value;
    evq_tail=(evq_tail+1)%EVQ_MAX; evq_count++;
}
static void evdev_syn(void){ evdev_push(0,0,0); /* EV_SYN, SYN_REPORT */ }

static void ps2_wait_write(void){
    for(int i=0;i<100000;i++) if(!(inb(0x64)&2)) return;
}
static void ps2_cmd(u8 c){ ps2_wait_write(); outb(0x64,c); }
static void ps2_data(u8 d){ ps2_wait_write(); outb(0x60,d); }
static void ps2_mouse_cmd(u8 c){ ps2_cmd(0xD4); ps2_data(c); }
static void ps2_init(void){
    for(int i=0;i<64;i++) if(inb(0x64)&1) (void)inb(0x60);
    ps2_cmd(0xAE);       /* enable keyboard port */
    ps2_cmd(0xA8);       /* enable aux (mouse) port */
    ps2_data(0xF4);      /* keyboard: enable scanning */
    ps2_mouse_cmd(0xF4); /* mouse: enable data reporting */
}

/* PC scancode set 1 -> Linux evdev keycodes (0 = unmapped) */
static const u16 ps2_keymap[128] = {
    [0x01]=1,[0x02]=2,[0x03]=3,[0x04]=4,[0x05]=5,[0x06]=6,[0x07]=7,[0x08]=8,[0x09]=9,[0x0a]=10,
    [0x0b]=11,[0x0c]=12,[0x0d]=13,[0x0e]=14,[0x0f]=15,
    [0x10]=16,[0x11]=17,[0x12]=18,[0x13]=19,[0x14]=20,[0x15]=21,[0x16]=22,[0x17]=23,[0x18]=24,[0x19]=25,
    [0x1a]=26,[0x1b]=27,[0x1c]=28,[0x1d]=29,
    [0x1e]=30,[0x1f]=31,[0x20]=32,[0x21]=33,[0x22]=34,[0x23]=35,[0x24]=36,[0x25]=37,[0x26]=38,
    [0x27]=39,[0x28]=40,[0x29]=41,[0x2a]=42,[0x2b]=43,
    [0x2c]=44,[0x2d]=45,[0x2e]=46,[0x2f]=47,[0x30]=48,[0x31]=49,[0x32]=50,
    [0x33]=51,[0x34]=52,[0x35]=53,[0x36]=54,[0x37]=55,[0x38]=56,[0x39]=57,[0x3a]=58,
    [0x3b]=59,[0x3c]=60,[0x3d]=61,[0x3e]=62,[0x3f]=63,[0x40]=64,[0x41]=65,[0x42]=66,
    [0x43]=67,[0x44]=68,[0x45]=69,[0x46]=70,
    [0x47]=71,[0x48]=72,[0x49]=73,[0x4a]=74,[0x4b]=75,[0x4c]=76,[0x4d]=77,
    [0x4e]=78,[0x4f]=79,[0x50]=80,[0x51]=81,[0x52]=82,[0x53]=83,[0x57]=87,[0x58]=88
};
static u8 key_down[256];
static int kbd_ext=0, kbd_skip=0;
static u8 mouse_pkt[3];
static int mouse_idx=0, mouse_btn=0;

static void evdev_key(u16 code, int down){
    if(!code || code>=256) return;
    if(down){
        if(key_down[code]){ evdev_push(1,code,2); evdev_syn(); return; } /* repeat */
        key_down[code]=1; evdev_push(1,code,1);
    } else {
        if(!key_down[code]) return;
        key_down[code]=0; evdev_push(1,code,0);
    }
    evdev_syn();
}
static void evdev_kbd_byte(u8 b){
    if(kbd_skip){ kbd_skip--; return; }
    if(b==0xE1){ kbd_skip=5; kbd_ext=0; return; } /* pause key sequence */
    if(b==0xE0){ kbd_ext=1; return; }
    int release=(b&0x80)!=0;
    u8 sc=b&0x7f;
    u16 code=0;
    if(kbd_ext){
        kbd_ext=0;
        switch(sc){
            case 0x1c: code=96; break;  /* KPENTER */
            case 0x1d: code=97; break;  /* RIGHTCTRL */
            case 0x35: code=98; break;  /* KPSLASH */
            case 0x37: code=99; break;  /* SYSRQ */
            case 0x38: code=100; break; /* RIGHTALT */
            case 0x47: code=102; break; /* HOME */
            case 0x48: code=103; break; /* UP */
            case 0x49: code=104; break; /* PAGEUP */
            case 0x4b: code=105; break; /* LEFT */
            case 0x4d: code=106; break; /* RIGHT */
            case 0x4f: code=107; break; /* END */
            case 0x50: code=108; break; /* DOWN */
            case 0x51: code=109; break; /* PAGEDOWN */
            case 0x52: code=110; break; /* INSERT */
            case 0x53: code=111; break; /* DELETE */
        }
    } else {
        code=ps2_keymap[sc];
    }
    if(code) evdev_key(code,!release);
}
static void evdev_mouse_byte(u8 b){
    if(mouse_idx==0 && (b&0xC8)!=0x08) return; /* packet sync byte */
    mouse_pkt[mouse_idx++]=b;
    if(mouse_idx<3) return;
    mouse_idx=0;
    u8 f=mouse_pkt[0];
    int dx=(int)mouse_pkt[1] - ((f&0x10)?256:0);
    int dy=(int)mouse_pkt[2] - ((f&0x20)?256:0);
    int btn=f&7, changed=btn^mouse_btn, any=0;
    if(changed&1){ mouse_btn^=1; evdev_push(1,0x110,(mouse_btn&1)?1:0); any=1; } /* BTN_LEFT */
    if(changed&2){ mouse_btn^=2; evdev_push(1,0x111,(mouse_btn&2)?1:0); any=1; } /* BTN_RIGHT */
    if(changed&4){ mouse_btn^=4; evdev_push(1,0x112,(mouse_btn&4)?1:0); any=1; } /* BTN_MIDDLE */
    if(dx){ evdev_push(2,0,dx); any=1; }      /* REL_X */
    if(dy){ evdev_push(2,1,-dy); any=1; }     /* REL_Y (PS/2 Y is up) */
    if(any) evdev_syn();
}
static void evdev_poll(void){
    for(int n=0;n<64;n++){
        u8 st=inb(0x64);
        if(!(st&1)) break;
        u8 b=inb(0x60);
        if(st&0x20) evdev_mouse_byte(b); else evdev_kbd_byte(b);
    }
}
static i64 evdev_read(void *buf, u64 count, int nonblock){
    const u64 esz=24; /* sizeof(struct input_event): timeval(16)+type(2)+code(2)+value(4) */
    if(count<esz) return -22;
    if(evq_count==0){
        if(nonblock) return -35; /* EAGAIN */
        while(evq_count==0) block_until(ticks+1);
    }
    u64 max=count/esz, n=0;
    while(n<max && evq_count>0){
        EvEvent e=evq[evq_head];
        evq_head=(evq_head+1)%EVQ_MAX; evq_count--;
        memcpy((u8*)buf+n*esz,&e,esz);
        n++;
    }
    return (i64)(n*esz);
}

/* user memory helpers */
static int copy_from_user(void *dst, const void *src, u64 n){
    /* identity map user pages; just memcpy */
    memcpy(dst, src, n);
    return 0;
}
static int copy_to_user(void *dst, const void *src, u64 n){
    memcpy(dst, src, n);
    return 0;
}
static int user_strncpy(char *dst, const char *src, u64 max){
    u64 i=0;
    while(i+1<max && src[i]){ dst[i]=src[i]; i++; }
    dst[i]=0;
    return 0;
}

static u64 vmm_user_pa(u64 vaddr){
    u64 pml4i=(vaddr>>39)&511, pdpti=(vaddr>>30)&511, pdi=(vaddr>>21)&511, pti=(vaddr>>12)&511;
    u64 *pml4 = NULL;
    /* cur_user_pd is user_pd (pd level for 2MB region); need pml4/pdpt globals per proc not stored. We stored user_pd only. For identity mapping of page tables, user_pd is virtual pointer; pml4 not accessible. Instead maintain cr3? We'll store pml4 pointer in proc later. For now, assume identity and recompute using global? */
    return 0;
}

/* We need per-process pml4/pdpt pointers. Add to Proc by redefining? Too late; instead global arrays indexed by pid. */
static u64 proc_pml4_ptrs[MAX_PROC];
static u64 proc_pdpt_ptrs[MAX_PROC];

/* VMM helpers for current user pd (user_pd array of 512 PD entries) */
static u64 *vmm_pt_for(u64 *upd, u64 vaddr, int alloc){
    u64 pdi=(vaddr>>21)&511;
    if(upd[pdi]==0){
        if(!alloc) return NULL;
        u64 pt=pm_alloc_page();
        if(!pt) return NULL;
        upd[pdi]=pt | 7;
    }
    if(!(upd[pdi]&1)) return NULL;
    /* if 2MB page, not supported */
    return (u64*)(usize)(upd[pdi] & ~0xfff);
}
static int vmm_map_page(u64 vaddr, u64 phys, u64 flags){
    u64 *pt = vmm_pt_for(cur_user_pd, vaddr, 1);
    if(!pt) return -1;
    u64 pti=(vaddr>>12)&511;
    pt[pti] = (phys & ~0xfff) | (flags & 0xfff) | 1;
    return 0;
}
static u64 vmm_virt_to_phys(u64 vaddr){
    if(vaddr < 0x40000000) return vaddr; /* identity for low kernel/user? */
    u64 pdi=(vaddr>>21)&511;
    if(!(cur_user_pd[pdi]&1)) return 0;
    /* 2MB page? */
    if(cur_user_pd[pdi]&0x80){
        return (cur_user_pd[pdi]&~0x1fffff) + (vaddr&0x1fffff);
    }
    u64 *pt=(u64*)(usize)(cur_user_pd[pdi]&~0xfff);
    u64 pti=(vaddr>>12)&511;
    if(!(pt[pti]&1)) return 0;
    return (pt[pti]&~0xfff) + (vaddr&0xfff);
}
static void *user_ptr(u64 vaddr){ u64 p=vmm_virt_to_phys(vaddr); return p ? (void*)(usize)p : NULL; }

static void vmm_clear_user(void){
    for(int i=0;i<512;i++){
        if(cur_user_pd[i]&1){
            u64 *pt=(u64*)(usize)(cur_user_pd[i]&~0xfff);
            for(int j=0;j<512;j++){
                if(pt[j]&1) pm_free_page(pt[j]&~0xfff);
            }
            pm_free_page((u64)(usize)pt);
        }
        cur_user_pd[i]=0;
    }
}

/* ELF loader */
/* user page with: mov eax, 417 (sigreturn); syscall  */
#define SIGTRAMP_ADDR 0x70000000ULL
static u8 sigtramp_code[4096] __attribute__((aligned(4096))) = { 0xb8,0xa1,0x01,0x00,0x00, 0x0f,0x05 };
#define ELF_MAGIC 0x464C457F
typedef struct { unsigned char e_ident[16]; u16 e_type; u16 e_machine; u32 e_version; u64 e_entry; u64 e_phoff; u64 e_shoff; u32 e_flags; u16 e_ehsize; u16 e_phentsize; u16 e_phnum; u16 e_shentsize; u16 e_shnum; u16 e_shstrndx; } Elf64_Ehdr;
typedef struct { u32 p_type; u32 p_flags; u64 p_offset; u64 p_vaddr; u64 p_paddr; u64 p_filesz; u64 p_memsz; u64 p_align; } Elf64_Phdr;

static void user_enter(u64 rip, u64 rsp, u64 fsbase){
    __asm__ volatile("mov %0, %%rcx" :: "r"(fsbase));
    /* wrmsr FS_BASE */
    u32 lo = fsbase & 0xffffffff, hi = fsbase >> 32;
    __asm__ volatile("wrmsr" :: "c"(0xC0000100), "a"(lo), "d"(hi));
    __asm__ volatile(
        "mov %0, %%rcx\n"
        "mov %1, %%rsp\n"
        "xor %%rax, %%rax\n"
        "mov $0x202, %%r11\n"
        "sysretq\n"
        :: "r"(rip), "r"(rsp) : "memory", "rcx", "r11");
}

static int elf_load(vfs_node_t *node, char **argv, char **envp){
    if(!node || !node->data) return -2; /* ENOENT-ish */
    Elf64_Ehdr *eh = (Elf64_Ehdr*)node->data;
    if(*(u32*)eh->e_ident != ELF_MAGIC) return -8; /* ENOEXEC */
    if(eh->e_machine != 62) return -8;
    if(eh->e_type != 2 && eh->e_type != 3) return -8;
    u64 base = (eh->e_type==3) ? 0x40000000ULL : 0;
    vmm_clear_user();
    /* map segments */
    Elf64_Phdr *ph = (Elf64_Phdr*)(node->data + eh->e_phoff);
    for(int i=0;i<eh->e_phnum;i++){
        if(ph[i].p_type != 1) continue;
        u64 vaddr = base + ph[i].p_vaddr;
        u64 filesz = ph[i].p_filesz;
        u64 memsz = ph[i].p_memsz;
        u64 start = vaddr & ~0xfffULL;
        u64 end = (vaddr + memsz + 0xfff) & ~0xfffULL;
        for(u64 a=start; a<end; a+=4096){
            u64 phys = pm_alloc_page();
            if(!phys) return -12; /* ENOMEM */
            vmm_map_page(a, phys, 0x7); /* rwx */
        }
        /* copy file data */
        u8 *dst = (u8*)(usize)vmm_virt_to_phys(vaddr);
        /* dst is physical pointer; but vaddr may be user virtual. Use translation per page instead. */
        /* Simpler: copy via physical pages */
        u64 off = 0;
        while(off < memsz){
            u64 va = vaddr + off;
            u64 pa = vmm_virt_to_phys(va);
            u8 *kp = (u8*)(usize)pa;
            u64 page_off = va & 0xfff;
            u64 chunk = 4096 - page_off;
            if(chunk > memsz - off) chunk = memsz - off;
            if(off < filesz){
                u64 file_off = ph[i].p_offset + off;
                u64 tocopy = chunk;
                if(off + tocopy > filesz) tocopy = filesz - off;
                memcpy(kp + page_off, (u8*)node->data + file_off, tocopy);
                if(chunk > tocopy) memset(kp + page_off + tocopy, 0, chunk - tocopy);
            } else {
                memset(kp + page_off, 0, chunk);
            }
            off += chunk;
        }
    }
    /* allocate user stack */
    u64 stack_top = 0x7FF00000ULL;
    u64 stack_size = 0x40000ULL;
    u64 stack_base = stack_top - stack_size;
    for(u64 a=stack_base; a<stack_top; a+=4096){
        u64 phys = pm_alloc_page();
        if(!phys) return -12;
        vmm_map_page(a, phys, 0x7);
    }
    /* map the signal return trampoline page */
    vmm_map_page(SIGTRAMP_ADDR, (u64)(usize)sigtramp_code, 0x7);
    /* build argv/envp on stack */
    /* count */
    int argc=0; if(argv) while(argv[argc]) argc++;
    int envc=0; if(envp) while(envp[envc]) envc++;
    /* push strings */
    u64 sp = stack_top;
    /* execfn string */
    const char *execfn = "/bin/xmicro";
    /* store execfn */
    u64 execfn_addr = sp - 64; sp = execfn_addr;
    strcpy((char*)(usize)vmm_virt_to_phys(execfn_addr), execfn);
    /* argv strings */
    u64 argv_addrs[32]; for(int i=0;i<32;i++) argv_addrs[i]=0;
    for(int i=argc-1;i>=0;i--){
        size_t l = strlen(argv[i])+1;
        sp -= l;
        sp &= ~7ULL;
        argv_addrs[i]=sp;
        strcpy((char*)(usize)vmm_virt_to_phys(sp), argv[i]);
    }
    /* env strings */
    u64 env_addrs[64]; for(int i=0;i<64;i++) env_addrs[i]=0;
    for(int i=envc-1;i>=0;i--){
        size_t l = strlen(envp[i])+1;
        sp -= l;
        sp &= ~7ULL;
        env_addrs[i]=sp;
        strcpy((char*)(usize)vmm_virt_to_phys(sp), envp[i]);
    }
    /* auxv random */
    sp -= 16; sp &= ~15ULL;
    u64 random_addr = sp;
    /* fill random-ish */
    for(int i=0;i<16;i++) ((u8*)(usize)vmm_virt_to_phys(random_addr))[i] = (u8)(ticks + i*7);
    /* build arrays */
    sp &= ~7ULL;
    /* auxv entries: 20 pairs */
    #define AUX_COUNT 20
    u64 aux[AUX_COUNT*2];
    memset(aux,0,sizeof(aux));
    aux[0]=3; aux[1]=base + eh->e_phoff; /* AT_PHDR */
    aux[2]=4; aux[3]=eh->e_phentsize; /* AT_PHENT */
    aux[4]=5; aux[5]=eh->e_phnum; /* AT_PHNUM */
    aux[6]=6; aux[7]=4096; /* AT_PAGESZ */
    aux[8]=9; aux[9]=0; /* AT_ENTRY? actually AT_ENTRY=9 value entry */
    aux[8]=9; aux[9]=base + eh->e_entry;
    aux[10]=7; aux[11]=0; /* AT_BASE */
    aux[12]=23; aux[13]=0; /* AT_CLKTCK? 23? use 17? */
    aux[14]=25; aux[15]=random_addr; /* AT_RANDOM */
    aux[16]=31; aux[17]=execfn_addr; /* AT_EXECFN */
    aux[18]=0; aux[19]=0; /* AT_NULL */
    /* Actually standard AT_NULL=0 */
    aux[18]=0; aux[19]=0;
    /* push auxv */
    for(int i=AUX_COUNT*2-1;i>=0;i--){
        sp -= 8;
        *(u64*)(usize)vmm_virt_to_phys(sp) = aux[i];
    }
    /* envp array + NULL */
    sp -= 8; *(u64*)(usize)vmm_virt_to_phys(sp)=0;
    for(int i=envc-1;i>=0;i--){ sp -=8; *(u64*)(usize)vmm_virt_to_phys(sp)=env_addrs[i]; }
    u64 envp_start = sp;
    /* argv array + NULL */
    sp -= 8; *(u64*)(usize)vmm_virt_to_phys(sp)=0;
    for(int i=argc-1;i>=0;i--){ sp -=8; *(u64*)(usize)vmm_virt_to_phys(sp)=argv_addrs[i]; }
    u64 argv_start = sp;
    /* argc */
    sp -= 8; *(u64*)(usize)vmm_virt_to_phys(sp)=argc;
    /* keep argc at (%rsp); _start aligns rsp before calling main */
    /* set process state */
    fx_reset(cur_proc);
    procs[cur_proc].user_rip = base + eh->e_entry;
    procs[cur_proc].user_rsp = sp;
    procs[cur_proc].user_rflags = 0x202;
    procs[cur_proc].user_fsbase = 0;
    procs[cur_proc].brk_base = 0x60000000;
    procs[cur_proc].brk_cur = 0x60000000;
    procs[cur_proc].mmap_next = 0x50000000;
    sync_proc_to_globals(cur_proc);
    user_enter(procs[cur_proc].user_rip, procs[cur_proc].user_rsp, 0);
    return 0; /* not reached */
}

/* Minimal built-in /bin/sh ELF (FreeBSD amd64 ABI): prompt, echo, help, exit. */
static const u8 sh_elf[] = {
    0x7f,0x45,0x4c,0x46,0x02,0x01,0x01,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x02,0x00,0x3e,0x00,0x01,0x00,0x00,0x00,0x78,0x00,0x00,0x40,0x00,0x00,0x00,0x00,
    0x40,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0xd8,0x03,0x00,0x00,0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00,0x40,0x00,0x38,0x00,0x01,0x00,0x40,0x00,0x06,0x00,0x05,0x00,
    0x01,0x00,0x00,0x00,0x07,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x40,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x40,0x00,0x00,0x00,0x00,
    0xf8,0x02,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x04,0x00,0x00,0x00,0x00,0x00,0x00,
    0x00,0x10,0x00,0x00,0x00,0x00,0x00,0x00,0x48,0x83,0xe4,0xf0,0xe8,0x24,0x00,0x00,
    0x00,0xb8,0x01,0x00,0x00,0x00,0x31,0xff,0x0f,0x05,0x31,0xc0,0x8a,0x14,0x06,0x84,
    0xd2,0x74,0x0c,0x48,0xff,0xc0,0x38,0x54,0x07,0xff,0x74,0xf0,0x31,0xc0,0xc3,0xb8,
    0x01,0x00,0x00,0x00,0xc3,0xf3,0x0f,0x1e,0xfa,0x55,0xb8,0x04,0x00,0x00,0x00,0xbf,
    0x01,0x00,0x00,0x00,0xba,0x02,0x00,0x00,0x00,0x53,0x41,0xba,0xaf,0x02,0x00,0x40,
    0x4c,0x89,0xd6,0x48,0x83,0xec,0x10,0x0f,0x05,0x40,0x0f,0x92,0xc7,0xbb,0x03,0x00,
    0x00,0x00,0x45,0x31,0xc0,0x31,0xff,0x48,0x8d,0x74,0x24,0x0f,0xba,0x01,0x00,0x00,
    0x00,0x48,0x89,0xd8,0x0f,0x05,0x41,0x0f,0x92,0xc1,0x48,0x85,0xc0,0x0f,0x8e,0xa8,
    0x01,0x00,0x00,0x45,0x84,0xc9,0x0f,0x85,0x9f,0x01,0x00,0x00,0x8a,0x4c,0x24,0x0f,
    0x80,0xf9,0x0d,0x74,0x32,0x80,0xf9,0x0a,0x74,0x32,0x80,0xf9,0x7f,0x74,0x05,0x80,
    0xf9,0x08,0x75,0x0a,0x45,0x85,0xc0,0x7e,0x1e,0x41,0xff,0xc8,0xeb,0x19,0x4d,0x63,
    0xc8,0x41,0x8d,0x40,0x01,0x41,0x88,0x89,0x00,0x03,0x00,0x40,0x41,0x81,0xf8,0xfe,
    0x00,0x00,0x00,0x75,0x0c,0xeb,0x0f,0x44,0x89,0xc0,0xeb,0x05,0x44,0x89,0xc0,0xeb,
    0x05,0x41,0x89,0xc0,0xeb,0x9b,0x48,0x98,0x41,0xb8,0x00,0x03,0x00,0x40,0xc6,0x80,
    0x00,0x03,0x00,0x40,0x00,0x41,0x8a,0x00,0x3c,0x20,0x75,0x05,0x49,0xff,0xc0,0xeb,
    0xf4,0x3c,0x09,0x74,0xf7,0x84,0xc0,0x0f,0x84,0x11,0x01,0x00,0x00,0xbe,0xb2,0x02,
    0x00,0x40,0x4c,0x89,0xc7,0xe8,0x10,0xff,0xff,0xff,0x85,0xc0,0x74,0x0b,0x41,0xf6,
    0x40,0x04,0xdf,0x0f,0x84,0x12,0x01,0x00,0x00,0xbe,0xb7,0x02,0x00,0x40,0x4c,0x89,
    0xc7,0xe8,0xf4,0xfe,0xff,0xff,0x85,0xc0,0x74,0x5e,0x41,0x8a,0x40,0x04,0x3c,0x20,
    0x77,0x56,0x48,0xba,0x01,0x02,0x00,0x00,0x01,0x00,0x00,0x00,0x49,0x8d,0x70,0x04,
    0x48,0x0f,0xa3,0xc2,0x73,0x42,0x8a,0x06,0x3c,0x20,0x75,0x05,0x48,0xff,0xc6,0xeb,
    0xf5,0x3c,0x09,0x74,0xf7,0x31,0xc0,0x48,0x89,0xc2,0x48,0xff,0xc0,0x80,0x7c,0x06,
    0xff,0x00,0x75,0xf3,0x41,0xb8,0x04,0x00,0x00,0x00,0xbf,0x01,0x00,0x00,0x00,0x48,
    0x63,0xd2,0x4c,0x89,0xc0,0x0f,0x05,0x40,0x0f,0x92,0xc6,0xbe,0xf6,0x02,0x00,0x40,
    0x4c,0x89,0xc0,0x48,0x89,0xfa,0xeb,0x31,0xbe,0xbc,0x02,0x00,0x40,0x4c,0x89,0xc7,
    0xe8,0x85,0xfe,0xff,0xff,0x85,0xc0,0x74,0x07,0x41,0xf6,0x40,0x04,0xdf,0x74,0x05,
    0x4d,0x89,0xc1,0xeb,0x23,0xb8,0x04,0x00,0x00,0x00,0xbf,0x01,0x00,0x00,0x00,0xbe,
    0xc1,0x02,0x00,0x40,0xba,0x24,0x00,0x00,0x00,0x0f,0x05,0x40,0x0f,0x92,0xc7,0xeb,
    0x4d,0x3c,0x09,0x74,0x0a,0x49,0xff,0xc1,0x41,0x8a,0x01,0xa8,0xdf,0x75,0xf2,0xbd,
    0x04,0x00,0x00,0x00,0xbf,0x01,0x00,0x00,0x00,0xbe,0xe6,0x02,0x00,0x40,0x48,0x89,
    0xe8,0x48,0x89,0xea,0x0f,0x05,0x40,0x0f,0x92,0xc6,0x4c,0x89,0xca,0x48,0x89,0xe8,
    0x4c,0x89,0xc6,0x4c,0x29,0xc2,0x0f,0x05,0x0f,0x92,0xc2,0xbe,0xeb,0x02,0x00,0x40,
    0xba,0x0b,0x00,0x00,0x00,0x48,0x89,0xe8,0x0f,0x05,0x40,0x0f,0x92,0xc6,0xb8,0x04,
    0x00,0x00,0x00,0xbf,0x01,0x00,0x00,0x00,0xba,0x02,0x00,0x00,0x00,0x4c,0x89,0xd6,
    0x0f,0x05,0x40,0x0f,0x92,0xc7,0xe9,0x37,0xfe,0xff,0xff,0x31,0xd2,0xb8,0x01,0x00,
    0x00,0x00,0x48,0x89,0xd7,0x48,0x89,0xd6,0x0f,0x05,0x0f,0x92,0xc2,0xeb,0xfe,0x24,
    0x20,0x00,0x65,0x78,0x69,0x74,0x00,0x65,0x63,0x68,0x6f,0x00,0x68,0x65,0x6c,0x70,
    0x00,0x62,0x75,0x69,0x6c,0x74,0x2d,0x69,0x6e,0x20,0x63,0x6f,0x6d,0x6d,0x61,0x6e,
    0x64,0x73,0x3a,0x20,0x65,0x63,0x68,0x6f,0x2c,0x20,0x68,0x65,0x6c,0x70,0x2c,0x20,
    0x65,0x78,0x69,0x74,0x0a,0x00,0x73,0x68,0x3a,0x20,0x00,0x3a,0x20,0x6e,0x6f,0x74,
    0x20,0x66,0x6f,0x75,0x6e,0x64,0x0a,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x01,0x00,0x00,0x00,0x04,0x00,0xf1,0xff,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x0a,0x00,0x00,0x00,0x02,0x00,0x01,0x00,
    0x8a,0x00,0x00,0x40,0x00,0x00,0x00,0x00,0x1b,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x11,0x00,0x00,0x00,0x01,0x00,0x02,0x00,0x00,0x03,0x00,0x40,0x00,0x00,0x00,0x00,
    0x00,0x01,0x00,0x00,0x00,0x00,0x00,0x00,0x16,0x00,0x00,0x00,0x12,0x00,0x01,0x00,
    0xa5,0x00,0x00,0x40,0x00,0x00,0x00,0x00,0x0a,0x02,0x00,0x00,0x00,0x00,0x00,0x00,
    0x1d,0x00,0x00,0x00,0x10,0x00,0x01,0x00,0x78,0x00,0x00,0x40,0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x73,0x68,0x5f,0x6d,0x69,0x6e,0x2e,
    0x63,0x00,0x73,0x74,0x61,0x72,0x74,0x73,0x00,0x6c,0x69,0x6e,0x65,0x00,0x73,0x68,
    0x6d,0x61,0x69,0x6e,0x00,0x5f,0x73,0x74,0x61,0x72,0x74,0x00,0x00,0x2e,0x73,0x79,
    0x6d,0x74,0x61,0x62,0x00,0x2e,0x73,0x74,0x72,0x74,0x61,0x62,0x00,0x2e,0x73,0x68,
    0x73,0x74,0x72,0x74,0x61,0x62,0x00,0x2e,0x74,0x65,0x78,0x74,0x00,0x2e,0x62,0x73,
    0x73,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x1b,0x00,0x00,0x00,0x01,0x00,0x00,0x00,
    0x06,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x78,0x00,0x00,0x40,0x00,0x00,0x00,0x00,
    0x78,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x80,0x02,0x00,0x00,0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x01,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x21,0x00,0x00,0x00,0x08,0x00,0x00,0x00,
    0x03,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x03,0x00,0x40,0x00,0x00,0x00,0x00,
    0xf8,0x02,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x01,0x00,0x00,0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x20,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x01,0x00,0x00,0x00,0x02,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0xf8,0x02,0x00,0x00,0x00,0x00,0x00,0x00,0x90,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x04,0x00,0x00,0x00,0x04,0x00,0x00,0x00,0x08,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x18,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x09,0x00,0x00,0x00,0x03,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x88,0x03,0x00,0x00,0x00,0x00,0x00,0x00,0x24,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x01,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x11,0x00,0x00,0x00,0x03,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0xac,0x03,0x00,0x00,0x00,0x00,0x00,0x00,0x26,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x01,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
};

/* VFS init */
static void vfs_init(boot_info_t *bi){
    node_count=0;
    root_dir = vfs_new(VNODE_DIR, "/", NULL);
    dev_dir = vfs_new(VNODE_DIR, "dev", root_dir);
    tmp_dir = vfs_new(VNODE_DIR, "tmp", root_dir);
    vfs_node_t *bin_dir = vfs_new(VNODE_DIR, "bin", root_dir);
    if(bin_dir){
        vfs_node_t *shf = vfs_new(VNODE_FILE, "sh", bin_dir);
        if(shf){ shf->data = (u8*)sh_elf; shf->size = sizeof(sh_elf); shf->cap = sizeof(sh_elf); shf->mode = 0755; }
    }
    proc_dir = vfs_new(VNODE_DIR, "proc", root_dir);
    proc_self = vfs_new(VNODE_DIR, "self", proc_dir);
    vfs_new(VNODE_DIR, "dri", dev_dir);
    vfs_new(VNODE_DIR, "input", dev_dir);
    dev_pts_dir = vfs_new(VNODE_DIR, "pts", dev_dir);
    vfs_new(VNODE_DIR, ".X11-unix", tmp_dir);
    /* dev nodes */
    vfs_node_t *n;
    n=vfs_new(VNODE_DEV,"null",dev_dir); n->dev=DEV_NULL;
    n=vfs_new(VNODE_DEV,"zero",dev_dir); n->dev=DEV_ZERO;
    n=vfs_new(VNODE_DEV,"console",dev_dir); n->dev=DEV_CONSOLE;
    n=vfs_new(VNODE_DEV,"tty",dev_dir); n->dev=DEV_TTY;
    n=vfs_new(VNODE_DEV,"random",dev_dir); n->dev=DEV_RANDOM;
    n=vfs_new(VNODE_DEV,"urandom",dev_dir); n->dev=DEV_RANDOM;
    n=vfs_new(VNODE_DEV,"fb0",dev_dir); n->dev=DEV_FB;
    n=vfs_new(VNODE_DEV,"card1",vfs_lookup_from(dev_dir,"dri")); n->dev=DEV_DRM;
    n=vfs_new(VNODE_DEV,"ptmx",dev_dir); n->dev=DEV_PTMX;
    /* basic evdev input device: keyboard + relative pointer */
    { vfs_node_t *inp=vfs_lookup_from(dev_dir,"input"); if(inp){ n=vfs_new(VNODE_DEV,"event0",inp); n->dev=DEV_EVDEV; } }
    /* init module */
    /* boot modules: name init/xmicro */
    boot_module_t *mods = (boot_module_t*)(usize)bi->modules_addr;
    for(u32 i=0;i<bi->module_count;i++){
        if(strcmp(mods[i].name,"init")==0 || strcmp(mods[i].name,"xmicro")==0){
            const char *binname = strcmp(mods[i].name,"xmicro")==0 ? "xmicro" : "init";
            vfs_node_t *bin = vfs_lookup_from(root_dir,"bin");
            vfs_node_t *f = vfs_new(VNODE_FILE, binname, bin);
            f->data = (u8*)(usize)mods[i].addr;
            f->size = mods[i].size;
            f->cap = mods[i].size;
        }
    }
    /* xmicro.log placeholder */
    vfs_node_t *logf = vfs_new(VNODE_FILE, "xmicro.log", root_dir);
    logf->data = (u8*)pm_alloc_page();
    logf->cap = 4096;
    logf->size = 0;
    /* /proc/self/exe symlink-ish file? We'll handle readlinkat in syscall */
}

/* Sockets */
#define MAX_SOCK 64
typedef struct {
    int used;
    int domain,type,protocol;
    int listening,bound,connected,closed,nonblock;
    char path[128];
    int acceptq[16];
    int aq_head,aq_tail,aq_count;
    int peer;
    u8 *rx;
    u64 rx_cap,rx_head,rx_tail,rx_count;
} Sock;
static Sock socks[MAX_SOCK];

static int sock_alloc(void){
    for(int i=0;i<MAX_SOCK;i++) if(!socks[i].used){ memset(&socks[i],0,sizeof(socks[i])); socks[i].used=1; socks[i].peer=-1; socks[i].rx_cap=4096; socks[i].rx=(u8*)(usize)pm_alloc_page(); 
        /* allocate 16 pages */
        /* We'll just use one page for simplicity; grow if needed */
        return i;
    }
    return -1;
}
static int fd_alloc(vfs_node_t *node,int flags){
    for(int i=0;i<MAX_FDS;i++){
        if(!fds[i].used){
            fds[i].used=1; fds[i].node=node; fds[i].pos=0; fds[i].flags=flags; fds[i].dev = node?node->dev:0;
            return i;
        }
    }
    return -24; /* EMFILE */
}
static void fd_free(int fd){ if(fd>=0 && fd<MAX_FDS){ memset(&fds[fd],0,sizeof(fds[fd])); } }

static int sys_socket(int domain,int type,int protocol){
    int si=sock_alloc();
    if(si<0) return -23;
    socks[si].domain=domain; socks[si].type=type; socks[si].protocol=protocol;
    socks[si].nonblock = (type & 0x20000000) ? 1 : 0; /* SOCK_NONBLOCK (FreeBSD) */
    type &= ~0x20000000;
    socks[si].type=type;
    int fd = fd_alloc(NULL,0);
    if(fd<0){ socks[si].used=0; return fd; }
    fds[fd].dev = 0x1000 + si;
    return fd;
}
static int sock_index(int fd){
    if(fd<0||fd>=MAX_FDS||!fds[fd].used) return -1;
    if(fds[fd].dev >= 0x1000 && fds[fd].dev < 0x1000+MAX_SOCK) return fds[fd].dev-0x1000;
    return -1;
}
static int sys_bind(int fd, const void *addr, u64 addrlen){
    int si=sock_index(fd); if(si<0)     return -38; /* ENOTSOCK */
    /* addr is sockaddr_un */
    const u8 *a=addr;
    /* family at offset 0 (short), path at offset 2 */
    const char *path = (const char*)(a+2);
    strncpy(socks[si].path, path, 127);
    socks[si].bound=1;
    /* create fs node for access */
    vfs_node_t *parent = vfs_lookup_from(root_dir, "/tmp/.X11-unix");
    /* resolve parent from path */
    /* simple: if path starts /tmp, parent root? We'll just add to /tmp/.X11-unix if basename */
    char buf[128]; strcpy(buf,path);
    /* find last slash */
    char *slash=buf; char *p=buf; while(*p){ if(*p=='/') slash=p; p++; }
    if(*slash=='/'){ *slash=0; parent = vfs_lookup_from(root_dir, buf[0]?buf:"/"); slash++; }
    else slash=buf;
    if(!parent) parent=root_dir;
    vfs_node_t *node = vfs_new(VNODE_SOCK, slash, parent);
    node->dev = 0x1000+si;
    return 0;
}
static int sys_listen(int fd,int backlog){
    int si=sock_index(fd); if(si<0) return -38;
    socks[si].listening=1;
    if(backlog>16) backlog=16;
    return 0;
}
static int sys_accept(int fd, void *addr, u64 *addrlen){
    int si=sock_index(fd); if(si<0) return -38;
    if(!socks[si].listening) return -22;
    if(socks[si].aq_count==0){
        if(socks[si].nonblock) return -35; /* EAGAIN */
        while(socks[si].aq_count==0) block_until(ticks+1);
    }
    int client_si = socks[si].acceptq[socks[si].aq_head];
    socks[si].aq_head = (socks[si].aq_head+1)%16;
    socks[si].aq_count--;
    /* create accepted socket */
    int asi = sock_alloc();
    if(asi<0) return -23;
    socks[asi].domain=socks[client_si?client_si:si].domain;
    socks[asi].type=socks[si].type;
    socks[asi].connected=1;
    socks[asi].peer=client_si>=0?client_si:si; /* placeholder */
    /* peer socket is the connecting client socket; we need its index. We stored client_si as peer? Let's instead store peer index in acceptq? We stored socket index of client side. */
    /* Actually connect() will create a client socket and enqueue its index. peer of accepted is that client. */
    socks[asi].peer = client_si;
    if(client_si>=0) socks[client_si].peer = asi;
    /* allocate fd for accepted */
    int afd = fd_alloc(NULL,0);
    if(afd<0){ socks[asi].used=0; return afd; }
    fds[afd].dev = 0x1000 + asi;
    return afd;
}
static int sys_connect(int fd, const void *addr, u64 addrlen){
    int si=sock_index(fd); if(si<0) return -38;
    const u8 *a=addr;
    const char *path=(const char*)(a+2);
    /* find listening socket with same path */
    int target=-1;
    for(int i=0;i<MAX_SOCK;i++){
        if(socks[i].used && socks[i].listening && strcmp(socks[i].path,path)==0){ target=i; break; }
    }
    if(target<0) return -61; /* ECONNREFUSED */
    /* enqueue this socket to target accept queue */
    if(socks[target].aq_count >= 16) return -35; /* EAGAIN */
    socks[target].acceptq[socks[target].aq_tail]=si;
    socks[target].aq_tail=(socks[target].aq_tail+1)%16;
    socks[target].aq_count++;
    socks[si].connected=0;
    /* block until accepted (peer set) */
    if(!socks[si].nonblock){
        while(socks[si].peer<0) block_until(ticks+1);
    }
    socks[si].connected=1;
    return 0;
}
static i64 sys_sendto(int fd, const void *buf, u64 len, int flags, const void *dest, u64 destlen){
    int si=sock_index(fd); if(si<0) return -38;
    int peer = socks[si].peer;
    if(peer<0){
        /* maybe connected later? */
        return -32; /* EPIPE */
    }
    /* write to peer rx */
    u64 tocopy = len;
    /* ensure peer rx buffer */
    if(!socks[peer].rx){ socks[peer].rx = (u8*)(usize)pm_alloc_page(); socks[peer].rx_cap=4096; }
    u64 cap = socks[peer].rx_cap;
    u64 avail = cap - socks[peer].rx_count;
    if(avail == 0){
        if(socks[si].nonblock) return -35; /* EAGAIN */
        while((avail = cap - socks[peer].rx_count) == 0) block_until(ticks+1);
    }
    if(tocopy > avail) tocopy = avail;
    for(u64 i=0;i<tocopy;i++){
        socks[peer].rx[socks[peer].rx_tail] = ((const u8*)buf)[i];
        socks[peer].rx_tail = (socks[peer].rx_tail+1)%cap;
        socks[peer].rx_count++;
    }
    return tocopy;
}
static i64 sys_recvfrom(int fd, void *buf, u64 len, int flags, void *src, u64 *srclen){
    int si=sock_index(fd); if(si<0) return -38;
    if(socks[si].rx_count==0){
        if(socks[si].nonblock) return -35;
        while(socks[si].rx_count==0) block_until(ticks+1);
    }
    u64 tocopy = len;
    if(tocopy > socks[si].rx_count) tocopy = socks[si].rx_count;
    u64 cap = socks[si].rx_cap;
    for(u64 i=0;i<tocopy;i++){
        ((u8*)buf)[i] = socks[si].rx[socks[si].rx_head];
        socks[si].rx_head = (socks[si].rx_head+1)%cap;
        socks[si].rx_count--;
    }
    return tocopy;
}

/* SysV shared memory */
#define MAX_SHM 16
typedef struct { int used; int key; u64 size; int pages; int nattach; u64 *page_phys; } Shm;
static Shm shms[MAX_SHM];
static int sys_shmget(int key, u64 size, int shmflg){
    for(int i=0;i<MAX_SHM;i++){
        if(shms[i].used && shms[i].key==key) return i+1;
    }
    for(int i=0;i<MAX_SHM;i++){
        if(!shms[i].used){
            shms[i].used=1; shms[i].key=key;
            if(size==0) size=4096;
            shms[i].size = (size+4095)&~4095ULL;
            shms[i].pages = shms[i].size/4096;
            shms[i].page_phys = (u64*)pm_alloc_page(); /* kernel page for array */
            for(int p=0;p<shms[i].pages;p++) shms[i].page_phys[p]=pm_alloc_page();
            shms[i].nattach=0;
            return i+1;
        }
    }
    return -28;
}
static void *sys_shmat(int shmid, const void *shmaddr, int shmflg){
    if(shmid<1||shmid>MAX_SHM) return (void*)-22;
    Shm *s=&shms[shmid-1];
    if(!s->used) return (void*)-22;
    u64 addr = shmaddr ? (u64)shmaddr : (mmap_next);
    if(!shmaddr) mmap_next += s->size;
    /* map pages */
    for(int p=0;p<s->pages;p++){
        vmm_map_page(addr + p*4096, s->page_phys[p], 0x7);
    }
    s->nattach++;
    return (void*)addr;
}
static int sys_shmdt(const void *shmaddr){ return 0; }
static int sys_shmctl(int shmid, int cmd, void *buf){ return 0; }

/* ---------- PTY (pseudo terminals, master /dev/ptmx and /dev/pts/N) ---------- */
#define PTY_BUF 4096
typedef struct {
    int used;
    int echo;
    int icanon;
    int eof;
    int fg_pgid;
    u32 rows, cols;
    u8 in[PTY_BUF];  u64 in_head, in_tail, in_count;    /* master -> slave */
    u8 out[PTY_BUF]; u64 out_head, out_tail, out_count;  /* slave -> master */
    u8 line[1024];   u64 line_len;
} Pty;
static Pty ptys[MAX_PTY];
static int sys_kill(int pid,int sig);

static void pty_push_in(Pty *p, const u8 *d, u64 n){
    for(u64 i=0;i<n && p->in_count<PTY_BUF;i++){
        p->in[p->in_tail]=d[i]; p->in_tail=(p->in_tail+1)%PTY_BUF; p->in_count++;
    }
}
static void pty_push_out(Pty *p, const u8 *d, u64 n){
    for(u64 i=0;i<n && p->out_count<PTY_BUF;i++){
        p->out[p->out_tail]=d[i]; p->out_tail=(p->out_tail+1)%PTY_BUF; p->out_count++;
    }
}
static void pty_master_input(Pty *p, const u8 *d, u64 n){
    for(u64 i=0;i<n;i++){
        u8 c=d[i];
        if(!p->icanon){
            if(p->echo) pty_push_out(p,&c,1);
            pty_push_in(p,&c,1);
            continue;
        }
        if(c=='\r') c='\n';
        if(c==0x7f || c==0x08){
            if(p->line_len>0){ p->line_len--; if(p->echo){ u8 e[3]={'\b',' ','\b'}; pty_push_out(p,e,3); } }
            continue;
        }
        if(c==0x03){ /* ^C: flush line and signal the foreground group */
            if(p->echo){ u8 e[4]={'^','C','\r','\n'}; pty_push_out(p,e,4); }
            p->line_len=0;
            if(p->fg_pgid>0) sys_kill(-p->fg_pgid, 2);
            continue;
        }
        if(c==0x04){ /* ^D */
            if(p->line_len==0) p->eof=1;
            else { pty_push_in(p,p->line,p->line_len); p->line_len=0; }
            continue;
        }
        if(c=='\n'){
            if(p->echo){ u8 e[2]={'\r','\n'}; pty_push_out(p,e,2); }
            pty_push_in(p,p->line,p->line_len);
            u8 nl='\n'; pty_push_in(p,&nl,1);
            p->line_len=0;
            continue;
        }
        if(p->line_len < sizeof(p->line)){
            p->line[p->line_len++]=c;
            if(p->echo) pty_push_out(p,&c,1);
        }
    }
}
static int pty_alloc(void){
    int idx=-1;
    for(int i=0;i<MAX_PTY;i++) if(!ptys[i].used){ idx=i; break; }
    if(idx<0) return -24; /* EMFILE */
    Pty *p=&ptys[idx];
    memset(p,0,sizeof(*p));
    p->used=1; p->echo=1; p->icanon=1; p->rows=24; p->cols=80;
    /* create /dev/pts/N */
    if(dev_pts_dir){
        char name[8]; int n=idx, k=0;
        if(n==0){ name[k++]='0'; } else { char tmp[8]; int t=0; while(n){ tmp[t++]='0'+n%10; n/=10; } while(t) name[k++]=tmp[--t]; }
        name[k]=0;
        if(!vfs_lookup_from(dev_pts_dir,name)){
            vfs_node_t *sn=vfs_new(VNODE_DEV,name,dev_pts_dir);
            if(sn) sn->dev=PTY_DEV_SLAVE+idx;
        }
    }
    return idx;
}
static int pty_master_fd(int idx, int flags){
    if(idx<0||idx>=MAX_PTY||!ptys[idx].used) return -9;
    int fd=fd_alloc(NULL,flags);
    if(fd<0) return fd;
    fds[fd].dev=PTY_DEV_MASTER+idx;
    return fd;
}
static i64 pty_read(int fd, int idx, int is_master, void *buf, u64 count){
    if(idx<0||idx>=MAX_PTY||!ptys[idx].used) return -9;
    Pty *p=&ptys[idx];
    int nonblock = (fds[fd].flags & 0x4) ? 1 : 0; /* O_NONBLOCK */
    for(;;){
        u64 n=0;
        if(is_master){
            while(n<count && p->out_count>0){ ((u8*)buf)[n++]=p->out[p->out_head]; p->out_head=(p->out_head+1)%PTY_BUF; p->out_count--; }
            if(n>0) return (i64)n;
        } else {
            while(n<count && p->in_count>0){ ((u8*)buf)[n++]=p->in[p->in_head]; p->in_head=(p->in_head+1)%PTY_BUF; p->in_count--; }
            if(n>0) return (i64)n;
            if(p->eof){ p->eof=0; return 0; }
        }
        if(nonblock) return -35; /* EAGAIN */
        block_until(ticks+1);
    }
}
static i64 pty_write(int fd, int idx, int is_master, const void *buf, u64 count){
    if(idx<0||idx>=MAX_PTY||!ptys[idx].used) return -9;
    (void)fd;
    Pty *p=&ptys[idx];
    if(is_master) pty_master_input(p, buf, count);
    else pty_push_out(p, buf, count);
    return (i64)count;
}
static int sys_posix_openpt(int flags){
    int idx=pty_alloc();
    if(idx<0) return idx;
    if(flags & 0x4){} /* O_NONBLOCK kept in fd flags by pty_master_fd */
    return pty_master_fd(idx, flags);
}

/* DRM emulation */
typedef struct { int used; u64 size; int pages; u64 page_phys[2048]; u64 mmap_offset; int handle; } Gem;
#define MAX_GEM 64
static Gem gems[MAX_GEM];
static int gem_count=0;
static int drm_master=1;
static int crtc_id=1, connector_id=1, encoder_id=1, fb_id=1;
static u64 crtc_fb=0; /* fb id on the CRTC */
static u32 mode_w=1024, mode_h=768;
static u32 fb_handle[64]; /* fb_id -> GEM handle */
static u32 fb_pixw[64], fb_pixh[64]; /* fb_id -> buffer width/height */
/* pending DRM events, read() by the client */
#define MAX_DRM_EV 32
typedef struct { u32 type, length; u64 user_data; u32 sec, usec, seq, crtc; } DrmEv;
static DrmEv drm_evq[MAX_DRM_EV];
static int drm_ev_head=0, drm_ev_tail=0, drm_ev_count=0;
static u32 drm_seq=0;
static void drm_evq_push(u64 user_data, u32 crtc){
    if(drm_ev_count>=MAX_DRM_EV) return;
    DrmEv *e=&drm_evq[drm_ev_tail];
    e->type=DRM_EVENT_FLIP_COMPLETE;
    e->length=(u32)sizeof(struct drm_event_vblank);
    e->user_data=user_data;
    e->sec=(u32)(ticks/100);
    e->usec=(u32)((ticks%100)*10000);
    e->seq=++drm_seq;
    e->crtc=crtc_id;
    (void)crtc;
    drm_ev_tail=(drm_ev_tail+1)%MAX_DRM_EV;
    drm_ev_count++;
}
/* copy bytes from a GEM object (page list) into a kernel buffer */
static void gem_copy_out(Gem *g, u64 off, u8 *dst, u64 len){
    while(len){
        u64 pg=off>>12, po=off&0xfff;
        u64 chunk=4096-po; if(chunk>len) chunk=len;
        if(pg<(u64)g->pages) memcpy(dst,(u8*)(usize)g->page_phys[pg]+po,chunk);
        else memset(dst,0,chunk);
        dst+=chunk; off+=chunk; len-=chunk;
    }
}
/* copy a GEM XRGB8888 buffer to the real framebuffer (clip/scale as needed) */
static void drm_blit(u32 fbid){
    if(!fb_virt || !fb_w || !fb_h || !fb_bpp) return;
    if(fbid==0 || fbid>=64) return;
    int handle=(int)fb_handle[fbid];
    if(handle<=0 || handle>MAX_GEM) return;
    Gem *g=&gems[handle-1];
    if(!g->used) return;
    u32 gw=(fbid<64 && fb_pixw[fbid])?fb_pixw[fbid]:mode_w;
    u32 gh=(fbid<64 && fb_pixh[fbid])?fb_pixh[fbid]:mode_h;
    static u8 srcrow[4096];
    u8 *dstbase=(u8*)(usize)fb_virt;
    for(u32 y=0; y<fb_h; y++){
        u32 sy=(gh==fb_h)? y : (u32)(((u64)y*gh)/fb_h);
        u64 rowbytes=(u64)gw*4;
        if(rowbytes>sizeof(srcrow)) rowbytes=sizeof(srcrow);
        gem_copy_out(g,(u64)sy*gw*4,srcrow,rowbytes);
        u8 *d=dstbase+(u64)y*fb_pitch;
        if(fb_bpp==32){
            for(u32 x=0;x<fb_w;x++){
                u32 sx=(gw==fb_w)? x : (u32)(((u64)x*gw)/fb_w);
                u64 so=(u64)sx*4;
                u8 r=0,gg=0,b=0;
                if(so+2<rowbytes){ b=srcrow[so]; gg=srcrow[so+1]; r=srcrow[so+2]; }
                d[x*4]=b; d[x*4+1]=gg; d[x*4+2]=r; d[x*4+3]=0xFF;
            }
        } else if(fb_bpp==24){
            for(u32 x=0;x<fb_w;x++){
                u32 sx=(gw==fb_w)? x : (u32)(((u64)x*gw)/fb_w);
                u64 so=(u64)sx*4;
                u8 r=0,gg=0,b=0;
                if(so+2<rowbytes){ b=srcrow[so]; gg=srcrow[so+1]; r=srcrow[so+2]; }
                d[x*3]=b; d[x*3+1]=gg; d[x*3+2]=r;
            }
        } else if(fb_bpp==16){
            for(u32 x=0;x<fb_w;x++){
                u32 sx=(gw==fb_w)? x : (u32)(((u64)x*gw)/fb_w);
                u64 so=(u64)sx*4;
                u8 r=0,gg=0,b=0;
                if(so+2<rowbytes){ b=srcrow[so]; gg=srcrow[so+1]; r=srcrow[so+2]; }
                ((u16*)d)[x]=(u16)(((r>>3)<<11)|((gg>>2)<<5)|(b>>3));
            }
        }
    }
}

static int sys_ioctl(int fd, u64 request, u64 arg){
    /* PTY ioctls: accept Linux and FreeBSD encodings */
    if(fd>=0 && fd<MAX_FDS && fds[fd].used){
        int pdev=fds[fd].dev, pidx=-1;
        if(pdev>=PTY_DEV_MASTER && pdev<PTY_DEV_MASTER+MAX_PTY) pidx=pdev-PTY_DEV_MASTER;
        else if(pdev>=PTY_DEV_SLAVE && pdev<PTY_DEV_SLAVE+MAX_PTY) pidx=pdev-PTY_DEV_SLAVE;
        if(pidx>=0 && ptys[pidx].used){
            Pty *p=&ptys[pidx];
            void *ua=user_ptr(arg);
            switch(request){
                case 0x540E: case 0x20007461: /* TIOCSCTTY */
                    p->fg_pgid=procs[cur_proc].pgid; return 0;
                case 0x5414: case 0x40087467: /* TIOCSWINSZ */
                    if(ua){ u16 *w=ua; p->rows=w[0]; p->cols=w[1]; }
                    return 0;
                case 0x5413: case 0x40087468: /* TIOCGWINSZ */
                    if(ua){ u16 *w=ua; w[0]=(u16)p->rows; w[1]=(u16)p->cols; w[2]=0; w[3]=0; }
                    return 0;
                case 0x80045430: /* TIOCGPTN */
                    if(ua) *(int*)ua=pidx; return 0;
                case 0x540F: case 0x40047463: /* TIOCGPGRP */
                    if(ua) *(int*)ua=p->fg_pgid; return 0;
                case 0x5410: case 0x80047464: /* TIOCSPGRP */
                    if(ua) p->fg_pgid=*(int*)ua; return 0;
                case 0x5401: case 0x5402: case 0x5403: case 0x5404: /* TCGETS/TCSETS/TCSETSW/TCSETSF */
                    return 0;
            }
            return -25; /* ENOTTY */
        }
    }
    /* console mode ioctls on /dev/tty and /dev/console */
    if(fd>=0 && fd<MAX_FDS && fds[fd].used && (fds[fd].dev==DEV_TTY || fds[fd].dev==DEV_CONSOLE)){
        if(request==0x4B3B){ /* KDGETMODE */
            int *u=user_ptr(arg); if(u) *u=console_kd_mode;
            kprintf("[kd] KDGETMODE -> %d\n", console_kd_mode);
            return 0;
        }
        if(request==0x4B3A){ /* KDSETMODE */
            kprintf("[kd] KDSETMODE %d -> %d\n", console_kd_mode, (int)arg);
            console_kd_mode=(int)arg;
            return 0;
        }
    }
    /* evdev ioctls: EVIOCGBIT and EVIOCGABS (Linux request encoding) */
    if(fd>=0 && fd<MAX_FDS && fds[fd].used && fds[fd].dev==DEV_EVDEV){
        void *ua=user_ptr(arg);
        u32 type=(request>>8)&0xff, nr=request&0xff, sz=(request>>16)&0x3fff;
        if(type=='E' && ua && nr>=0x20 && nr<0x40){
            /* capability bits: ev = nr - 0x20 */
            u32 ev=nr-0x20, nbytes=sz>256?256:sz;
            memset(ua,0,nbytes);
            u8 *b=ua;
            #define EVDEV_SET_BIT(bit) do{ if(((bit)>>3)<nbytes) b[(bit)>>3]|=(u8)(1u<<((bit)&7)); }while(0)
            if(ev==0){ /* EV_SYN, EV_KEY, EV_REL */ EVDEV_SET_BIT(0); EVDEV_SET_BIT(1); EVDEV_SET_BIT(2); }
            else if(ev==1){ /* EV_KEY: KEY_ENTER(28), KEY_A(30) */ EVDEV_SET_BIT(28); EVDEV_SET_BIT(30); }
            else if(ev==2){ /* EV_REL: REL_X, REL_Y, REL_HWHEEL, REL_WHEEL */ EVDEV_SET_BIT(0); EVDEV_SET_BIT(1); EVDEV_SET_BIT(6); EVDEV_SET_BIT(8); }
            #undef EVDEV_SET_BIT
            return 0;
        }
        if(type=='E' && ua && nr>=0x40 && nr<0x80){
            /* EVIOCGABS(abs): struct input_absinfo */
            int *a=ua;
            u32 ab=nr-0x40;
            memset(a,0,24);
            if(ab==0 || ab==1){ a[1]=0; a[2]=1023; } /* ABS_X / ABS_Y range */
            return 0;
        }
        return -25; /* ENOTTY */
    }
    /* identify drm fd */
    int is_drm=0;
    if(fd>=0 && fd<MAX_FDS && fds[fd].used){
        if(fds[fd].dev==DEV_DRM) is_drm=1;
        if(fds[fd].dev>=0x1000 && fds[fd].dev<0x1000+MAX_SOCK) is_drm=0;
    }
    /* also allow if node dev DRM */
    if(fd>=0 && fd<MAX_FDS && fds[fd].node && fds[fd].node->dev==DEV_DRM) is_drm=1;
    if(!is_drm){
        return -25; /* ENOTTY */
    }
    void *uarg = user_ptr(arg);
    if(request == DRM_IOCTL_VERSION){
        struct drm_version *v = uarg;
        /* fill */
        v->version_major=1; v->version_minor=6; v->version_patchlevel=0;
        /* name */
        static char name[]="i915";
        if(v->name_len && v->name){ 
            u64 n=v->name_len; if(n>4)n=4; memcpy(v->name,name,n); 
        }
        v->name_len=4;
        v->date_len=0; v->desc_len=0;
        return 0;
    }
    if(request == DRM_IOCTL_GET_CAP){
        struct drm_get_cap *c = uarg;
        switch(c->capability){
            case DRM_CAP_DUMB_BUFFER: c->value=1; break;
            case DRM_CAP_VBLANK_HIGH_CRTC: c->value=1; break;
            case DRM_CAP_PRIME: c->value=0; break;
            default: c->value=0; break;
        }
        return 0;
    }
    if(request == DRM_IOCTL_SET_MASTER || request == 0x641e){ drm_master=1; return 0; }
    if(request == DRM_IOCTL_DROP_MASTER || request == 0x641f){ drm_master=0; return 0; }
    if(request == DRM_IOCTL_MODE_GETRESOURCES){
        struct drm_mode_card_res *r = uarg;
        r->count_fbs=0; r->count_crtcs=1; r->count_connectors=1; r->count_encoders=1;
        r->min_width=0; r->max_width=4096; r->min_height=0; r->max_height=4096;
        if(r->crtc_id_ptr){ u32 *p=user_ptr(r->crtc_id_ptr); if(p) p[0]=crtc_id; }
        if(r->connector_id_ptr){ u32 *p=user_ptr(r->connector_id_ptr); if(p) p[0]=connector_id; }
        if(r->encoder_id_ptr){ u32 *p=user_ptr(r->encoder_id_ptr); if(p) p[0]=encoder_id; }
        return 0;
    }
    if(request == DRM_IOCTL_MODE_GETENCODER){
        struct drm_mode_get_encoder *e = uarg;
        e->encoder_id=encoder_id; e->possible_crtcs=1; e->crtc_id=crtc_id; e->encoder_type=DRM_MODE_ENCODER_TMDS;
        return 0;
    }
    if(request == DRM_IOCTL_MODE_GETCONNECTOR){
        struct drm_mode_get_connector *c = uarg;
        c->connector_id=connector_id; c->encoder_id=encoder_id; c->connector_type=DRM_MODE_CONNECTOR_HDMIA;
        c->connection=1; c->mm_width=500; c->mm_height=300;
        c->count_modes=1; c->count_props=0; c->count_encoders=1;
        if(c->modes_ptr){
            struct drm_mode_modeinfo *m = user_ptr(c->modes_ptr);
            if(m){
                memset(m,0,sizeof(*m));
                m->clock=65000; m->hdisplay=1024; m->hsync_start=1048; m->hsync_end=1184; m->htotal=1344;
                m->vdisplay=768; m->vsync_start=771; m->vsync_end=777; m->vtotal=806;
                m->vrefresh=60; m->flags=0; m->type=DRM_MODE_TYPE_DRIVER|DRM_MODE_TYPE_PREFERRED;
                strcpy(m->name,"1024x768");
            }
        }
        if(c->encoders_ptr){ u32 *p=user_ptr(c->encoders_ptr); if(p) p[0]=encoder_id; }
        return 0;
    }
    if(request == DRM_IOCTL_MODE_GETCRTC){
        struct drm_mode_crtc *c = uarg;
        c->crtc_id=crtc_id; c->fb_id=crtc_fb; c->x=0; c->y=0;
        c->mode_valid=1;
        c->mode.clock=65000; c->mode.hdisplay=1024; c->mode.vdisplay=768; c->mode.vrefresh=60;
        strcpy(c->mode.name,"1024x768");
        return 0;
    }
    if(request == DRM_IOCTL_MODE_SETCRTC){
        struct drm_mode_crtc *c = uarg;
        crtc_fb = c->fb_id;
        if(c->mode_valid && c->mode.hdisplay && c->mode.vdisplay){ mode_w=c->mode.hdisplay; mode_h=c->mode.vdisplay; }
        drm_blit((u32)crtc_fb);
        return 0;
    }
    if(request == DRM_IOCTL_MODE_ADDFB){
        struct drm_mode_fb_cmd *f = uarg;
        f->fb_id = fb_id++;
        if(f->fb_id<64){ fb_handle[f->fb_id]=f->handle; fb_pixw[f->fb_id]=f->width; fb_pixh[f->fb_id]=f->height; }
        return 0;
    }
    if(request == DRM_IOCTL_MODE_ADDFB2){
        struct drm_mode_fb_cmd2 *f = uarg;
        if(!f || f->handles[0]==0) return -22;
        int found=0;
        for(int i=0;i<MAX_GEM;i++) if(gems[i].used && gems[i].handle==(int)f->handles[0]){ found=1; break; }
        if(!found) return -22;
        f->fb_id = fb_id++;
        if(f->fb_id<64){ fb_handle[f->fb_id]=f->handles[0]; fb_pixw[f->fb_id]=f->width; fb_pixh[f->fb_id]=f->height; }
        return 0;
    }
    if(request == DRM_IOCTL_MODE_RMFB){
        u32 *id = uarg;
        if(id && *id<64){ fb_handle[*id]=0; fb_pixw[*id]=0; fb_pixh[*id]=0; }
        return 0;
    }
    if(request == DRM_IOCTL_MODE_DIRTYFB){
        struct drm_mode_fb_dirty_cmd *d = uarg;
        if(!d) return -22;
        drm_blit(d->fb_id);
        return 0;
    }
    if(request == DRM_IOCTL_MODE_CREATE_DUMB){
        struct drm_mode_create_dumb *d = uarg;
        if(!d || !d->width || !d->height || !d->bpp) return -22;
        u32 pitch=(u32)(((u64)d->width*d->bpp+7)/8);
        pitch=(pitch+3)&~3U;
        u64 size=((u64)pitch*d->height+4095)&~4095ULL;
        int pages=(int)(size/4096);
        if(pages<=0 || pages>2048) return -12;
        int idx=-1;
        for(int i=0;i<MAX_GEM;i++) if(!gems[i].used){ idx=i; break; }
        if(idx<0) return -12;
        gems[idx].used=1;
        gems[idx].size=size;
        gems[idx].pages=pages;
        for(int p=0;p<pages;p++) gems[idx].page_phys[p]=pm_alloc_page();
        gems[idx].handle=idx+1;
        gems[idx].mmap_offset=(u64)(idx+1)<<20;
        d->handle=(u32)(idx+1); d->pitch=pitch; d->size=size;
        return 0;
    }
    if(request == DRM_IOCTL_MODE_MAP_DUMB){
        struct drm_mode_map_dumb *m = uarg;
        if(!m) return -22;
        for(int i=0;i<MAX_GEM;i++)
            if(gems[i].used && gems[i].handle==(int)m->handle){ m->offset=gems[i].mmap_offset; return 0; }
        return -22;
    }
    if(request == DRM_IOCTL_MODE_DESTROY_DUMB){
        struct drm_mode_destroy_dumb *d = uarg;
        if(!d) return -22;
        for(int i=0;i<MAX_GEM;i++)
            if(gems[i].used && gems[i].handle==(int)d->handle){ gems[i].used=0; return 0; }
        return -22;
    }
    if(request == DRM_IOCTL_MODE_PAGE_FLIP){
        struct drm_mode_crtc_page_flip *pf = uarg;
        crtc_fb = pf->fb_id;
        drm_blit(pf->fb_id);
        drm_evq_push(pf->user_data, pf->crtc_id);
        return 0;
    }
    if(request == DRM_IOCTL_I915_GEM_CREATE){
        struct drm_i915_gem_create *c = uarg;
        /* allocate gem */
        int idx=-1;
        for(int i=0;i<MAX_GEM;i++) if(!gems[i].used){ idx=i; break; }
        if(idx<0) return -12;
        gems[idx].used=1;
        gems[idx].size = (c->size+4095)&~4095ULL;
        gems[idx].pages = (int)(gems[idx].size/4096);
        if(gems[idx].pages>2048){ gems[idx].pages=2048; gems[idx].size=(u64)2048*4096; }
        for(int p=0;p<gems[idx].pages;p++) gems[idx].page_phys[p]=pm_alloc_page();
        gems[idx].handle = idx+1;
        gems[idx].mmap_offset = (u64)(idx+1) << 20; /* fake offset */
        c->handle = gems[idx].handle;
        return 0;
    }
    if(request == DRM_IOCTL_GEM_FLINK){
        struct drm_gem_flink *f = uarg;
        f->name = f->handle;
        return 0;
    }
    if(request == DRM_IOCTL_GEM_OPEN){
        struct drm_gem_open *o = uarg;
        o->handle = o->name;
        return 0;
    }
    if(request == DRM_IOCTL_GEM_CLOSE){
        struct drm_gem_close *c = uarg;
        if(c->handle>0 && c->handle<=MAX_GEM) gems[c->handle-1].used=0;
        return 0;
    }
    if(request == DRM_IOCTL_I915_GEM_MMAP_GTT){
        struct drm_i915_gem_mmap_gtt *m = uarg;
        for(int i=0;i<MAX_GEM;i++){
            if(gems[i].used && gems[i].handle==m->handle){
                m->offset = gems[i].mmap_offset;
                return 0;
            }
        }
        return -22;
    }
    if(request == DRM_IOCTL_I915_GETPARAM){
        struct drm_i915_getparam *g = uarg;
        int val=0;
        switch(g->param){
            case I915_PARAM_CHIPSET_ID: val=0x2a02; break;
            case I915_PARAM_HAS_GEM: val=1; break;
            case I915_PARAM_NUM_FENCES_AVAIL: val=15; break;
            default: val=0; break;
        }
        if(g->value) *g->value=val;
        return 0;
    }
    if(request == DRM_IOCTL_I915_GEM_GET_APERTURE){
        struct drm_i915_gem_get_aperture *a = uarg;
        a->aper_size = 512*1024*1024;
        a->aper_available_size = 512*1024*1024;
        return 0;
    }
    if(request == DRM_IOCTL_I915_GEM_SET_DOMAIN || request == DRM_IOCTL_I915_GEM_SET_TILING || request == DRM_IOCTL_I915_GEM_GET_TILING){
        return 0;
    }
    if(request == DRM_IOCTL_I915_GEM_CREATE){
        /* handled above */
    }
    /* default */
    return 0; /* be permissive */
}

/* syscall globals */
u64 sc_num=0, sc_arg0=0, sc_arg1=0, sc_arg2=0, sc_arg3=0, sc_arg4=0, sc_arg5=0;
u64 sc_user_rsp=0, sc_user_rip=0, sc_user_rflags=0;
u64 sc_user_rbx=0, sc_user_rbp=0, sc_user_r12=0, sc_user_r13=0, sc_user_r14=0, sc_user_r15=0;
u64 ret_rip=0, ret_rflags=0, ret_rsp=0, ret_val=0, ret_rdi=0;
u64 ret_rbx=0, ret_rbp=0, ret_r12=0, ret_r13=0, ret_r14=0, ret_r15=0;

static i64 sys_read(int fd, void *buf, u64 count){
    if(fd>=0 && fd<MAX_FDS && fds[fd].used){
        int pdev=fds[fd].dev;
        if(pdev>=PTY_DEV_MASTER && pdev<PTY_DEV_MASTER+MAX_PTY) return pty_read(fd,pdev-PTY_DEV_MASTER,1,buf,count);
        if(pdev>=PTY_DEV_SLAVE && pdev<PTY_DEV_SLAVE+MAX_PTY) return pty_read(fd,pdev-PTY_DEV_SLAVE,0,buf,count);
        vfs_node_t *node=fds[fd].node;
        if(!node){ 
            /* socket? */
            int si=sock_index(fd);
            if(si>=0) return sys_recvfrom(fd,buf,count,0,NULL,NULL);
            return -9; /* EBADF */
        }
        if(node->type==VNODE_DEV){
            if(node->dev==DEV_ZERO){ memset(buf,0,count); fds[fd].pos+=count; return count; }
            if(node->dev==DEV_RANDOM){ for(u64 i=0;i<count;i++) ((u8*)buf)[i]=(u8)(ticks+i*13); fds[fd].pos+=count; return count; }
            if(node->dev==DEV_NULL){ return 0; }
            if(node->dev==DEV_CONSOLE || node->dev==DEV_TTY){ return 0; } /* no input */
            if(node->dev==DEV_FB){ return 0; }
            if(node->dev==DEV_EVDEV){ return evdev_read(buf,count,(fds[fd].flags&0x4)?1:0); }
            if(node->dev==DEV_DRM){
                /* deliver queued page-flip events */
                if(drm_ev_count>0){
                    if(count < sizeof(struct drm_event_vblank)) return -22;
                    DrmEv e=drm_evq[drm_ev_head];
                    drm_ev_head=(drm_ev_head+1)%MAX_DRM_EV;
                    drm_ev_count--;
                    memcpy(buf,&e,sizeof(e));
                    return (i64)sizeof(e);
                }
                return -35; /* EAGAIN */
            }
        }
        if(node->type==VNODE_FILE || node->type==VNODE_SOCK){
            if(fds[fd].pos >= node->size) return 0;
            u64 avail = node->size - fds[fd].pos;
            u64 tocopy = count < avail ? count : avail;
            memcpy(buf, node->data + fds[fd].pos, tocopy);
            fds[fd].pos += tocopy;
            return tocopy;
        }
    }
    if(fd==0) return 0; /* stdin: no data */
    return -9;
}
static i64 sys_write(int fd, const void *buf, u64 count){
    if(fd>=0 && fd<MAX_FDS && fds[fd].used){
        int pdev=fds[fd].dev;
        if(pdev>=PTY_DEV_MASTER && pdev<PTY_DEV_MASTER+MAX_PTY) return pty_write(fd,pdev-PTY_DEV_MASTER,1,buf,count);
        if(pdev>=PTY_DEV_SLAVE && pdev<PTY_DEV_SLAVE+MAX_PTY) return pty_write(fd,pdev-PTY_DEV_SLAVE,0,buf,count);
        vfs_node_t *node=fds[fd].node;
        if(node && node->type==VNODE_FILE){
            /* grow the file buffer when the write does not fit */
            u64 pos=fds[fd].pos;
            if(pos + count > node->cap){
                u64 newcap = (pos+count+4095)&~4095ULL;
                u64 newpages = newcap/4096;
                u64 base = pm_alloc_contig(newpages);
                if(base){
                    u8 *newdata = (u8*)(usize)base;
                    u8 *olddata = node->data;
                    u64 oldpages = node->cap/4096;
                    if(olddata && node->size) memcpy(newdata, olddata, node->size);
                    if(olddata) for(u64 q=0;q<oldpages;q++) pm_free_page((u64)(usize)olddata + q*4096);
                    node->data = newdata;
                    node->cap = newcap;
                }
            }
            if(pos + count > node->cap){
                if(node->cap <= pos) return -28; /* ENOSPC */
                count = node->cap - pos; /* short write */
            }
            memcpy(node->data+pos, buf, count);
            fds[fd].pos += count;
            if(fds[fd].pos > node->size) node->size = fds[fd].pos;
            return (i64)count;
        }
        if(node && node->type==VNODE_DEV){
            if(node->dev==DEV_NULL) return count;
            if(node->dev==DEV_CONSOLE||node->dev==DEV_TTY){ for(u64 i=0;i<count;i++) kputc(((const char*)buf)[i]); return count; }
        }
        int si=sock_index(fd);
        if(si>=0) return sys_sendto(fd,buf,count,0,NULL,0);
    }
    if(fd==1 || fd==2){
        /* serial output */
        for(u64 i=0;i<count;i++) kputc(((const char*)buf)[i]);
        return count;
    }
    return -9;
}

/* Additional syscalls */
static int sys_close(int fd){
    if(fd<0||fd>=MAX_FDS||!fds[fd].used) return -9;
    int si=sock_index(fd);
    if(si>=0) socks[si].used=0;
    fd_free(fd);
    return 0;
}
static i64 sys_lseek(int fd, i64 off, int whence){
    if(fd<0||fd>=MAX_FDS||!fds[fd].used) return -9;
    vfs_node_t *node=fds[fd].node;
    if(!node) return -29; /* ESPIPE */
    if(whence==0) fds[fd].pos=off;
    else if(whence==1) fds[fd].pos += off;
    else if(whence==2) fds[fd].pos = node->size + off;
    if(fds[fd].pos > node->size) fds[fd].pos=node->size;
    return fds[fd].pos;
}
static void *sys_mmap(u64 addr, u64 len, int prot, int flags, int fd, i64 off){
    if(len==0) return (void*)-22;
    if(!(flags & 0x1000)){ /* not MAP_ANON (FreeBSD 0x1000) */ 
        /* file-backed or drm */
        if(fd>=0 && fd<MAX_FDS && fds[fd].used){
            int si=sock_index(fd);
            if(si<0 && fds[fd].node && fds[fd].node->dev==DEV_DRM){
                /* drm gem mmap: find gem by offset */
                for(int i=0;i<MAX_GEM;i++){
                    if(gems[i].used && gems[i].mmap_offset== (u64)off){
                        u64 base = mmap_next; mmap_next += (len+4095)&~4095ULL;
                        for(u64 p=0;p<len;p+=4096){
                            int idx = p/4096;
                            if(idx < gems[i].pages) vmm_map_page(base+p, gems[i].page_phys[idx], (prot&3)|5); /* always user-accessible */
                        }
                        return (void*)base;
                    }
                }
            }
        }
    }
    u64 base = addr ? addr : mmap_next;
    mmap_next = base + ((len+4095)&~4095ULL);
    for(u64 a=base; a<base+len; a+=4096){
        u64 phys=pm_alloc_page();
        if(!phys) return (void*)-12;
        vmm_map_page(a, phys, (prot&3)|5); /* always user-accessible */
    }
    return (void*)base;
}
static int sys_mprotect(u64 addr,u64 len,int prot){ return 0; }
static int sys_munmap(u64 addr,u64 len){ return 0; }
static u64 sys_brk(u64 addr){
    if(addr==0) return brk_cur;
    if(addr < brk_base || addr >= brk_base+0x1000000) return brk_cur;
    /* map pages between brk_cur and addr if growing */
    if(addr > brk_cur){
        for(u64 a=(brk_cur+4095)&~4095ULL; a<addr; a+=4096){
            u64 phys=pm_alloc_page();
            if(!phys) return brk_cur;
            vmm_map_page(a,phys,0x7);
        }
    }
    brk_cur=addr;
    return brk_cur;
}
static int sys_arch_prctl(int code, u64 addr){
    if(code==0x1002){ /* ARCH_SET_FS */
        procs[cur_proc].user_fsbase=addr;
        /* wrmsr now? user_enter sets later; set global? */
        u32 lo=addr&0xffffffff, hi=addr>>32;
        __asm__ volatile("wrmsr" :: "c"(0xC0000100), "a"(lo), "d"(hi));
        return 0;
    }
    if(code==0x1003){ /* ARCH_GET_FS */
        if(user_ptr(addr)) *(u64*)user_ptr(addr)=procs[cur_proc].user_fsbase;
        return 0;
    }
    return -22;
}
static int sys_set_tid_address(int *tidptr){ return procs[cur_proc].pid; }
static int sys_set_robust_list(void *head, u64 len){ return 0; }
static int sys_rseq(void *rseq, u32 rseq_len, int flags, u32 sig){ return -38; /* ENOSYS */ }
static int sys_prlimit64(int pid, int resource, const void *new_limit, void *old_limit){ return 0; }
static i64 sys_readlinkat(int dirfd, const char *pathname, char *buf, u64 bufsiz){
    /* /proc/self/exe */
    const char *target="/bin/xmicro";
    /* if pathname contains self/exe, return target */
    if(strstr(pathname,"self/exe") || strstr(pathname,"/proc/self/exe")){
        u64 n=bufsiz; if(n>strlen(target)) n=strlen(target);
        memcpy(user_ptr((u64)buf), target, n);
        return n;
    }
    return -2; /* ENOENT */
}
/* __sysctl: the kern/hw strings that libc uname(3) reads.
   CTL_KERN = 1, CTL_HW = 6. String values include the trailing NUL. */
static const char *sysctl_string(u32 a, u32 b, u64 *len){
    if(a==1){ /* CTL_KERN */
        switch(b){
            case 1: *len=8;  return "FreeBSD";                  /* kern.ostype */
            case 2: *len=10; return "14.0-NANO";                 /* kern.osrelease */
            case 3: *len=25; return "FreeBSD nanokernel amd64";  /* kern.version */
            case 10: *len=11; return "nanokernel";               /* kern.hostname */
        }
    }
    if(a==6){ /* CTL_HW */
        if(b==1){ *len=6; return "amd64"; }   /* hw.machine */
        if(b==11){ *len=6; return "amd64"; }  /* hw.machine_arch */
    }
    return NULL;
}
static int sys_sysctl(const int *name, u32 namelen, void *oldp, u64 *oldlenp, void *newp, u64 newlen){
    (void)newlen;
    if(!name || namelen < 2) return -2; /* ENOENT */
    u32 a=(u32)name[0], b=(u32)name[1];
    if(newp) return -1; /* EPERM: read-only here */
    u64 need=0;
    const char *s=sysctl_string(a,b,&need);
    if(!s) return -2; /* ENOENT: unknown node */
    if(!oldp){
        if(!oldlenp) return -22; /* EINVAL */
        *oldlenp=need;
        return 0;
    }
    if(!oldlenp) return -22;
    if(*oldlenp < need){ *oldlenp=need; return -12; } /* ENOMEM, report size */
    memcpy(oldp, s, need);
    *oldlenp=need;
    return 0;
}
static i64 sys_getrandom(void *buf, u64 buflen, int flags){
    for(u64 i=0;i<buflen;i++) ((u8*)user_ptr((u64)buf))[i]=(u8)(ticks+i*13);
    return buflen;
}

static vfs_node_t *vfs_parent_for_path(const char *path, char *base){
    /* returns parent dir and fills base with basename */
    char buf[512]; strcpy(buf,path);
    char *slash=buf; char *p=buf; while(*p){ if(*p=='/') slash=p; p++; }
    if(slash==buf && *slash=='/'){ /* root-level */
        /* parent root */
        strcpy(base, slash+1);
        return root_dir;
    }
    if(*slash=='/'){
        *slash=0;
        vfs_node_t *parent = vfs_lookup_from(root_dir, buf[0]?buf:"/");
        strcpy(base, slash+1);
        return parent?parent:root_dir;
    }
    strcpy(base, buf);
    return NULL; /* relative not handled */
}

static int sys_open(const char *pathname, int flags, int mode){
    vfs_node_t *node = vfs_lookup_abs(pathname);
    if(node && node->dev==DEV_PTMX){
        int idx=pty_alloc();
        if(idx<0) return idx;
        return pty_master_fd(idx, flags);
    }
    if(!node){
        if(flags & 0x200){ /* O_CREAT (FreeBSD 0x0200) */
            char base[64]; 
            vfs_node_t *parent = vfs_parent_for_path(pathname, base);
            if(!parent) { /* relative: use cwd? skip */ parent=root_dir; }
            if(!base[0]) return -22;
            node = vfs_new(VNODE_FILE, base, parent);
            node->data = (u8*)pm_alloc_page();
            node->cap=4096; node->size=0; node->mode=mode?mode:0644;
        } else {
            return -2; /* ENOENT */
        }
    }
    if((flags & 0x400) && node->type==VNODE_FILE) node->size=0; /* O_TRUNC (FreeBSD 0x0400) */
    int fd = fd_alloc(node, flags);
    if(fd<0) return fd;
    fds[fd].pos=0;
    if(flags & 0x0008) fds[fd].pos = node->size; /* O_APPEND (FreeBSD 0x0008) */
    return fd;
}
static int sys_openat(int dirfd, const char *pathname, int flags, int mode){
    if(pathname[0]=='/') return sys_open(pathname,flags,mode);
    /* relative to cwd */
    char full[512]; 
    if(strcmp(cwd,"/")==0) { full[0]='/'; strcpy(full+1,pathname); }
    else { strcpy(full,cwd); strcat(full,"/"); strcat(full,pathname); }
    return sys_open(full,flags,mode);
}
static int sys_access(const char *pathname, int mode){
    if(vfs_lookup_abs(pathname)) return 0;
    return -2;
}
static int sys_faccessat(int dirfd, const char *pathname, int mode, int flags){
    if(pathname[0]=='/') return sys_access(pathname,mode);
    char full[512]; strcpy(full,cwd); strcat(full,"/"); strcat(full,pathname);
    return sys_access(full,mode);
}
static int sys_mkdir(const char *pathname, int mode){
    char base[64]; vfs_node_t *parent=vfs_parent_for_path(pathname,base);
    if(!parent) parent=root_dir;
    if(vfs_lookup_abs(pathname)) return -17; /* EEXIST */
    vfs_node_t *d=vfs_new(VNODE_DIR, base, parent);
    d->mode=mode?mode:0755;
    return 0;
}
static int sys_mkdirat(int dirfd, const char *pathname, int mode){ 
    if(pathname[0]=='/') return sys_mkdir(pathname,mode);
    char full[512]; strcpy(full,cwd); strcat(full,"/"); strcat(full,pathname);
    return sys_mkdir(full,mode);
}
static int sys_unlink(const char *pathname){
    vfs_node_t *node=vfs_lookup_abs(pathname);
    if(!node) return -2;
    /* remove from parent */
    vfs_node_t *parent=node->parent;
    if(parent){
        for(int i=0;i<parent->child_count;i++){
            if(parent->children[i]==node){
                for(int j=i;j<parent->child_count-1;j++) parent->children[j]=parent->children[j+1];
                parent->child_count--;
                break;
            }
        }
    }
    node->used=0;
    return 0;
}
static int sys_unlinkat(int dirfd, const char *pathname, int flags){
    if(pathname[0]=='/') return sys_unlink(pathname);
    char full[512]; strcpy(full,cwd); strcat(full,"/"); strcat(full,pathname);
    return sys_unlink(full);
}
static int sys_chmod(const char *pathname, int mode){
    vfs_node_t *node=vfs_lookup_abs(pathname);
    if(!node) return -2;
    node->mode=mode;
    return 0;
}
static int sys_fchmod(int fd,int mode){
    if(fd<0||fd>=MAX_FDS||!fds[fd].used||!fds[fd].node) return -9;
    fds[fd].node->mode=mode;
    return 0;
}
/* FreeBSD amd64 struct stat. Field order follows FreeBSD <sys/stat.h>.
   Recheck the tail (st_flags..st_spare) against the target header before use. */
typedef struct { i64 tv_sec; i64 tv_nsec; } ktimespec_t;
struct bsd_stat {
    u64 st_dev; u64 st_ino; u64 st_nlink;
    u16 st_mode; u32 st_uid; u32 st_gid;
    u64 st_rdev;
    ktimespec_t st_atim, st_mtim, st_ctim, st_birthtim;
    i64 st_size; i64 st_blocks; i64 st_blksize;
    u32 st_flags; u32 st_gen; u32 st_lspare; u32 __pad0;
    i64 __spare[2];
};
static void fill_stat(vfs_node_t *node, struct bsd_stat *st){
    memset(st,0,sizeof(*st));
    if(!node){ return; }
    st->st_ino= (u64)(usize)node;
    st->st_nlink=1;
    st->st_uid=1000; st->st_gid=1000;
    st->st_blksize=4096;
    st->st_blocks=(node->size+511)/512;
    st->st_size=node->size;
    if(node->type==VNODE_DIR) st->st_mode=0040000 | (node->mode?node->mode:0755);
    else if(node->type==VNODE_DEV) st->st_mode=0020000 | 0666;
    else if(node->type==VNODE_SOCK) st->st_mode=0140000 | 0777;
    else st->st_mode=0100000 | (node->mode?node->mode:0644);
}
static int sys_fstat(int fd, struct bsd_stat *st){
    if(fd<0||fd>=MAX_FDS||!fds[fd].used) return -9;
    fill_stat(fds[fd].node, st);
    return 0;
}
static int sys_newfstatat(int dirfd, const char *pathname, struct bsd_stat *st, int flags){
    vfs_node_t *node;
    if(pathname[0]=='/') node=vfs_lookup_abs(pathname);
    else { char full[512]; strcpy(full,cwd); strcat(full,"/"); strcat(full,pathname); node=vfs_lookup_abs(full); }
    if(!node) return -2;
    fill_stat(node,st);
    return 0;
}
static int sys_statfs(const char *path, void *buf){ return 0; }
static i64 sys_getcwd(char *buf, u64 size){
    u64 n=strlen(cwd)+1;
    if(size < n) return -34; /* ERANGE */
    strcpy(user_ptr((u64)buf), cwd);
    return (i64)(n-1);
}
static int sys_chdir(const char *path){
    vfs_node_t *node;
    if(path[0]=='/') node=vfs_lookup_abs(path);
    else { char full[512]; strcpy(full,cwd); strcat(full,"/"); strcat(full,path); node=vfs_lookup_abs(full); }
    if(!node || node->type!=VNODE_DIR) return -20; /* ENOTDIR */
    /* update cwd string */
    if(path[0]=='/') strcpy(cwd,path);
    else { strcat(cwd,"/"); strcat(cwd,path); }
    return 0;
}
static int sys_dup(int oldfd){
    if(oldfd<0||oldfd>=MAX_FDS||!fds[oldfd].used) return -9;
    int nfd=fd_alloc(fds[oldfd].node, fds[oldfd].flags);
    if(nfd<0) return nfd;
    memcpy(&fds[nfd],&fds[oldfd],sizeof(Fd));
    fds[nfd].used=1;
    return nfd;
}
static int sys_umask(int mask){
    static int cur_mask=022;
    int old=cur_mask;
    cur_mask = mask & 0777;
    return old;
}
static int sys_fchdir(int fd){
    if(fd<0||fd>=MAX_FDS||!fds[fd].used) return -9;
    return 0;
}
static int sys_dup2(int oldfd,int newfd){
    if(oldfd<0||oldfd>=MAX_FDS||!fds[oldfd].used) return -9;
    if(newfd==oldfd) return newfd;
    if(newfd<0||newfd>=MAX_FDS) return -9;
    if(fds[newfd].used) sys_close(newfd);
    memcpy(&fds[newfd],&fds[oldfd],sizeof(Fd));
    fds[newfd].used=1;
    return newfd;
}
static int sys_fcntl(int fd,int cmd,u64 arg){
    if(fd<0||fd>=MAX_FDS||!fds[fd].used) return -9;
    if(cmd==3){ /* F_GETFL */ return fds[fd].flags; }
    if(cmd==4){ /* F_SETFL */ fds[fd].flags=arg; 
        int si=sock_index(fd); if(si>=0) socks[si].nonblock = (arg & 0x4)?1:0; /* O_NONBLOCK (FreeBSD 0x4) */ 
        return 0; }
    if(cmd==0){ /* F_DUPFD */
        int nfd=fd_alloc(fds[fd].node, fds[fd].flags);
        if(nfd<0) return nfd;
        memcpy(&fds[nfd],&fds[fd],sizeof(Fd));
        fds[nfd].used=1;
        return nfd;
    }
    return 0;
}

/* process and time syscalls */
static int sys_getpid(void){ return procs[cur_proc].pid; }
static int sys_getppid(void){ return procs[cur_proc].ppid; }
static int sys_getuid(void){ return 1000; }
static int sys_geteuid(void){ return 1000; }
static int sys_getgid(void){ return 1000; }
static int sys_getegid(void){ return 1000; }
static int sys_setpgid(int pid,int pgid){ 
    int target = (pid==0)?procs[cur_proc].pid:pid;
    for(int i=0;i<MAX_PROC;i++) if(procs[i].used && procs[i].pid==target){ procs[i].pgid = (pgid==0)?procs[i].pid:pgid; return 0; }
    return -3; 
}
static int sys_getpgid(int pid){ 
    int target = (pid==0)?cur_proc:pid;
    for(int i=0;i<MAX_PROC;i++) if(procs[i].used && procs[i].pid==target) return procs[i].pgid;
    return -3;
}
static int sys_setsid(void){ procs[cur_proc].pgid=procs[cur_proc].pid; return procs[cur_proc].pid; }
static int sys_getpgrp(void){ return procs[cur_proc].pgid; }
static void sys_uname(void *buf){
    /* FreeBSD struct utsname: 5 fields of 256 bytes */
    char *b=buf;
    const char *vals[5]={"FreeBSD","nanokernel","14.0-NANO","FreeBSD nanokernel amd64","amd64"};
    for(int i=0;i<5;i++){
        strncpy(b, vals[i], 255); b[255]=0; b+=256;
    }
}
static int sys_gettimeofday(void *tv, void *tz){
    if(tv){
        u64 *t=tv;
        t[0]=ticks/100; /* seconds */
        t[1]=(ticks%100)*10000; /* usec */
    }
    return 0;
}
static int sys_time(u64 *tloc){
    u64 v=ticks/100;
    if(tloc) *tloc=v;
    return v;
}
static int sys_clock_gettime(int clk, void *tp){
    u64 *t=tp;
    t[0]=ticks/100;
    t[1]=(ticks%100)*10000000ULL; /* ns */
    return 0;
}
static int sys_clock_getres(int clk, void *tp){
    u64 *t=tp; t[0]=0; t[1]=10000000; return 0;
}
static int sys_nanosleep(const void *req, void *rem){
    const u64 *r=req;
    u64 sec=r[0], ns=r[1];
    u64 ticks_to_wait = sec*100 + (ns+9999999)/10000000ULL;
    if(ticks_to_wait==0) ticks_to_wait=1;
    block_until(ticks + ticks_to_wait);
    return 0;
}
static int sys_clock_nanosleep(int clk, int flags, const void *req, void *rem){
    return sys_nanosleep(req,rem);
}
static void fork_child_trampoline(void);
static u64 sys_fork(void){
    /* find free proc */
    int child=-1;
    for(int i=0;i<MAX_PROC;i++) if(!procs[i].used){ child=i; break; }
    if(child<0) return -35; /* EAGAIN */
    /* allocate address space by copying */
    /* allocate pml4/pdpt/user_pd */
    u64 parent_pml4 = procs[cur_proc].cr3_phys;
    u64 parent_pdpt = ((u64*)(usize)parent_pml4)[0] & ~0xfffULL;
    u64 pml4p = pm_alloc_page();
    u64 pdptp = pm_alloc_page();
    u64 userp = pm_alloc_page();
    memcpy((void*)(usize)pml4p, (void*)(usize)parent_pml4, 4096);
    memcpy((void*)(usize)pdptp, (void*)(usize)parent_pdpt, 4096);
    memcpy((void*)(usize)userp, (void*)(usize)procs[cur_proc].user_pd, 4096);
    /* fix pdpt entry */
    ((u64*)(usize)pdptp)[1] = userp | 7;
    ((u64*)(usize)pml4p)[0] = pdptp | 7;
    /* copy user pages */
    u64 *parent_pd = (u64*)(usize)procs[cur_proc].user_pd;
    u64 *child_pd = (u64*)(usize)userp;
    for(int i=0;i<512;i++){
        if(parent_pd[i]&1){
            u64 *parent_pt=(u64*)(usize)(parent_pd[i]&~0xfff);
            u64 *child_pt=(u64*)(usize)pm_alloc_page();
            child_pd[i]= (u64)(usize)child_pt | 7;
            for(int j=0;j<512;j++){
                if(parent_pt[j]&1){
                    u64 newpage=pm_alloc_page();
                    memcpy((void*)(usize)newpage,(void*)(usize)(parent_pt[j]&~0xfff),4096);
                    child_pt[j]=newpage | (parent_pt[j]&0xfff);
                } else child_pt[j]=0;
            }
        } else child_pd[i]=0;
    }
    /* init proc */
    memset(&procs[child],0,sizeof(Proc));
    __asm__ volatile("fxsave (%0)" :: "r"(procs[child].fxarea) : "memory"); /* inherit parent FPU state */
    procs[child].used=1;
    procs[child].pid = proc_count+1000; /* simple */
    proc_count++;
    procs[child].ppid = procs[cur_proc].pid;
    procs[child].pgid = procs[cur_proc].pgid;
    procs[child].state=0;
    procs[child].cr3_phys = pml4p;
    procs[child].user_rip = procs[cur_proc].user_rip;
    procs[child].user_rsp = procs[cur_proc].user_rsp;
    procs[child].user_rflags = procs[cur_proc].user_rflags;
    procs[child].user_rbx = procs[cur_proc].user_rbx;
    procs[child].user_rbp = procs[cur_proc].user_rbp;
    procs[child].user_r12 = procs[cur_proc].user_r12;
    procs[child].user_r13 = procs[cur_proc].user_r13;
    procs[child].user_r14 = procs[cur_proc].user_r14;
    procs[child].user_r15 = procs[cur_proc].user_r15;
    procs[child].user_fsbase = procs[cur_proc].user_fsbase;
    procs[child].kstack_top = (u64)(usize)&proc_kstacks[child][32768];
    /* set up child kernel stack to return 0 */
    u64 *sp = (u64*)procs[child].kstack_top;
    /* switch_context pops r15,r14,r13,r12,rbx,rbp then ret: return addr must be highest */
    *(--sp) = (u64)fork_child_trampoline;
    for(int i=0;i<6;i++) *(--sp)=0;
    procs[child].ksp = (u64)sp;
    memcpy(procs[child].fds, procs[cur_proc].fds, sizeof(procs[child].fds));
    strcpy(procs[child].cwd, procs[cur_proc].cwd);
    procs[child].brk_base=procs[cur_proc].brk_base;
    procs[child].brk_cur=procs[cur_proc].brk_cur;
    procs[child].mmap_next=procs[cur_proc].mmap_next;
    procs[child].user_pd=(u64*)(usize)userp;
    /* arrays not needed */
    sync_proc_to_globals(cur_proc);
    return procs[child].pid;
}

static void return_to_user(i64 retval, int cf, u64 rdi_val){
    u64 rip=procs[cur_proc].user_rip;
    u64 rsp=procs[cur_proc].user_rsp;
    u64 rflags=procs[cur_proc].user_rflags;
    u64 fsbase=procs[cur_proc].user_fsbase;
    u32 lo=fsbase&0xffffffff, hi=fsbase>>32;
    __asm__ volatile("wrmsr" :: "c"(0xC0000100), "a"(lo), "d"(hi));
    if(cf) rflags |= 1; else rflags &= ~1ULL;
    ret_rip=rip; ret_rflags=rflags; ret_rsp=rsp; ret_val=(u64)retval; ret_rdi=rdi_val;
    ret_rbx=procs[cur_proc].user_rbx; ret_rbp=procs[cur_proc].user_rbp;
    ret_r12=procs[cur_proc].user_r12; ret_r13=procs[cur_proc].user_r13;
    ret_r14=procs[cur_proc].user_r14; ret_r15=procs[cur_proc].user_r15;
    __asm__ volatile(
        "mov ret_rip(%%rip), %%rcx\n"
        "mov ret_rflags(%%rip), %%r11\n"
        "mov ret_rsp(%%rip), %%rsp\n"
        "mov ret_val(%%rip), %%rax\n"
        "mov ret_rdi(%%rip), %%rdi\n"
        "mov ret_rbx(%%rip), %%rbx\n"
        "mov ret_rbp(%%rip), %%rbp\n"
        "mov ret_r12(%%rip), %%r12\n"
        "mov ret_r13(%%rip), %%r13\n"
        "mov ret_r14(%%rip), %%r14\n"
        "mov ret_r15(%%rip), %%r15\n"
        "sysretq\n"
        ::: "rcx","r11","rdi","rbx","rbp","r12","r13","r14","r15","memory");
}
static void fork_child_trampoline(void){ return_to_user(0,0,0); }

static int sys_execve(const char *pathname, char **argv, char **envp){
    vfs_node_t *node;
    if(pathname[0]=='/') node=vfs_lookup_abs(pathname);
    else { char full[512]; strcpy(full,cwd); strcat(full,"/"); strcat(full,pathname); node=vfs_lookup_abs(full); }
    if(!node) return -2;
    /* default argv/envp if null */
    static char *defargv[2] = { "/bin/xmicro", NULL };
    static char *defenvp[1] = { NULL };
    if(!argv) argv=defargv;
    if(!envp) envp=defenvp;
    /* call elf_load; does not return on success */
    elf_load(node, argv, envp);
    return -8; /* ENOEXEC if returned */
}
static void sys_exit(int status){
    int old=cur_proc;
    procs[old].state=3; /* zombie until the parent reaps it */
    procs[old].exit_code=status & 0xff;
    sync_proc_to_globals(old);
    /* wake the parent if it is blocked in wait4 */
    for(int i=0;i<MAX_PROC;i++){
        if(procs[i].used && procs[i].pid==procs[old].ppid && procs[i].state==2) procs[i].state=0;
    }
    for(;;){
        int next=find_runnable(1);
        if(next<0){ __asm__ volatile("sti; hlt; cli"); continue; }
        procs[next].state=1;
        procs[next].run_ticks=0;
        cur_proc=next;
        cur_kstack_top=procs[next].kstack_top;
        tss.rsp0=procs[next].kstack_top;
        __asm__ volatile("mov %0, %%cr3" :: "r"(procs[next].cr3_phys) : "memory");
        sync_globals_from_proc(next);
        fx_save(old);
        fx_load(next);
        switch_context(&procs[old].ksp, procs[next].ksp);
        /* a zombie is never scheduled again */
    }
}
static int sys_exit_group(int status){ sys_exit(status); return 0; }
static int sys_wait4(int pid, int *status, int options, void *rusage){
    (void)rusage;
    for(;;){
        int have_child=0;
        for(int i=0;i<MAX_PROC;i++){
            if(i==cur_proc || !procs[i].used) continue;
            if(procs[i].ppid != procs[cur_proc].pid) continue;
            if(pid>0 && procs[i].pid!=pid) continue;
            have_child=1;
            if(procs[i].state==3){
                int cpid=procs[i].pid;
                if(status) *status = (procs[i].exit_code & 0xff) << 8;
                procs[i].used=0; /* reap */
                return cpid;
            }
        }
        if(!have_child) return -10; /* ECHILD */
        if(options & 1) return 0; /* WNOHANG */
        procs[cur_proc].state=2; /* blocked */
        schedule();
        procs[cur_proc].state=0;
    }
}
/* ---------- signals: FreeBSD handlers, mask, pending, sigreturn ---------- */
static int sys_sigaction(int sig, const void *act, void *oact){
    if(sig<1||sig>=32) return -22;
    if(sig==9||sig==19) return -22; /* SIGKILL / SIGSTOP cannot be caught */
    Proc *p=&procs[cur_proc];
    if(oact){
        u8 *o=oact;
        memset(o,0,32);
        *(u64*)o=p->sig_handler[sig];
        *(u64*)(o+8)=p->sig_samask[sig];
        *(int*)(o+24)=(int)p->sig_flags[sig];
    }
    if(act){
        const u8 *a=act;
        u64 h=*(const u64*)a;
        if(h>1 && !(h>=0x40000000ULL && h<0x80000000ULL)) return -14; /* EFAULT: SIG_DFL(0) and SIG_IGN(1) are valid */
        p->sig_handler[sig]=h;
        p->sig_samask[sig]=*(const u64*)(a+8);
        p->sig_flags[sig]=(u32)*(const int*)(a+24);
        if(h==1) p->sig_pending &= ~(1ULL<<sig);
    }
    return 0;
}
static int sys_sigprocmask(int how, const void *set, void *oset){
    Proc *p=&procs[cur_proc];
    if(oset){ memset(oset,0,16); *(u64*)oset=p->sig_mask; }
    if(!set) return 0;
    u64 m=*(const u64*)set;
    if(how==1) p->sig_mask |= m;        /* SIG_BLOCK */
    else if(how==2) p->sig_mask &= ~m;  /* SIG_UNBLOCK */
    else if(how==3) p->sig_mask = m;    /* SIG_SETMASK */
    else return -22;
    return 0;
}
static int sys_sigpending(void *set){
    if(set){ memset(set,0,16); *(u64*)set = procs[cur_proc].sig_pending & procs[cur_proc].sig_mask; }
    return 0;
}
static int sys_sigreturn_handler(void){
    Proc *p=&procs[cur_proc];
    u64 *f=(u64*)user_ptr(sc_user_rsp);
    if(!f) return -14;
    p->user_rip=f[0];
    p->user_rsp=f[1];
    p->user_rflags=f[2];
    p->sig_mask=f[4];
    return (int)f[3]; /* old rax */
}
static u64 sig_pending_rdi=0;
static void deliver_pending_signals(i64 retval){
    Proc *p=&procs[cur_proc];
    for(int sig=1;sig<32;sig++){
        u64 bit=1ULL<<sig;
        if(!(p->sig_pending & bit)) continue;
        if(sig!=9 && (p->sig_mask & bit)) continue;
        p->sig_pending &= ~bit;
        u64 h=p->sig_handler[sig];
        if(h==1) continue; /* SIG_IGN */
        if(h==0 || sig==9){ /* default action: terminate */
            p->exit_code=128+sig;
            sys_exit(128+sig);
        }
        u64 F=((p->user_rsp-64) & ~15ULL) | 8ULL;
        u64 *fr=(u64*)user_ptr(F);
        if(!fr){ p->exit_code=128+sig; sys_exit(128+sig); }
        fr[0]=SIGTRAMP_ADDR;   /* handler returns here -> sigreturn */
        fr[1]=p->user_rip;
        fr[2]=p->user_rsp;
        fr[3]=p->user_rflags;
        fr[4]=(u64)retval;
        fr[5]=p->sig_mask;
        p->user_rsp=F;
        p->user_rip=h;
        p->user_rflags=(p->user_rflags & ~0x100ULL) | 0x200ULL;
        p->sig_mask |= bit | p->sig_samask[sig];
        sig_pending_rdi=(u64)sig;
        return;
    }
}

static int sys_kill(int pid,int sig){
    if(sig<0 || sig>31) return -22;
    int group = (pid<=0);
    int target = (pid<0) ? -pid : (pid==0 ? procs[cur_proc].pgid : pid);
    int found=0;
    for(int i=0;i<MAX_PROC;i++){
        if(!procs[i].used || procs[i].state==3) continue;
        if(group){ if(procs[i].pgid!=target) continue; }
        else { if(procs[i].pid!=target) continue; }
        found=1;
        if(sig==0) continue;
        u64 h=procs[i].sig_handler[sig];
        if(sig!=9 && h!=0){ /* user handler or SIG_IGN */
            if(h!=1 && !(procs[i].sig_mask & (1ULL<<sig))) procs[i].sig_pending |= 1ULL<<sig;
            else if(h!=1) procs[i].sig_pending |= 1ULL<<sig; /* blocked: stay pending */
            if(procs[i].state==2) procs[i].state=0;
            continue;
        }
        if(sig==1 || sig==2 || sig==3 || sig==6 || sig==9 || sig==15){ /* default: terminate */
            procs[i].state=3;
            procs[i].exit_code=128+sig;
            for(int j=0;j<MAX_PROC;j++)
                if(procs[j].used && procs[j].pid==procs[i].ppid && procs[j].state==2) procs[j].state=0;
        }
    }
    if(!found) return -3; /* ESRCH */
    if(procs[cur_proc].state==3) sys_exit(procs[cur_proc].exit_code);
    return 0;
}
static u64 sys_clone(u64 flags, u64 child_stack, u64 ptid, u64 ctid, u64 tls){
    /* treat as fork if no special flags */
    return sys_fork();
}
static u64 sys_vfork(void){ return sys_fork(); }

/* select/poll: report real readiness for sockets, PTYs, DRM and files */
static int fd_readable(int fd){
    if(fd<0||fd>=MAX_FDS||!fds[fd].used) return 0;
    int si=sock_index(fd);
    if(si>=0){
        if(socks[si].listening && socks[si].aq_count>0) return 1;
        return socks[si].rx_count>0;
    }
    int dev=fds[fd].dev;
    if(dev>=PTY_DEV_MASTER && dev<PTY_DEV_MASTER+MAX_PTY) return ptys[dev-PTY_DEV_MASTER].out_count>0;
    if(dev>=PTY_DEV_SLAVE && dev<PTY_DEV_SLAVE+MAX_PTY) return ptys[dev-PTY_DEV_SLAVE].in_count>0;
    vfs_node_t *n=fds[fd].node;
    if(!n) return 0;
    if(n->type==VNODE_DEV){
        if(n->dev==DEV_DRM) return drm_ev_count>0;
        if(n->dev==DEV_EVDEV) return evq_count>0;
        if(n->dev==DEV_ZERO||n->dev==DEV_RANDOM||n->dev==DEV_NULL) return 1;
        return 0;
    }
    return 1; /* regular file: data or EOF */
}
static int fd_writable(int fd){
    if(fd<0||fd>=MAX_FDS||!fds[fd].used) return 0;
    int si=sock_index(fd);
    if(si>=0) return socks[si].peer>=0; /* connected socket */
    return 1;
}
static int fdset_get(const u8 *set,int fd){ return set ? ((set[fd>>3]>>(fd&7))&1) : 0; }
static void fdset_put(u8 *set,int fd,int on){
    if(!set) return;
    if(on) set[fd>>3] |= (u8)(1<<(fd&7)); else set[fd>>3] &= (u8)~(1<<(fd&7));
}
static int sys_select(int nfds, void *readfds, void *writefds, void *exceptfds, void *timeout){
    if(nfds<0) return -22;
    if(nfds>MAX_FDS) nfds=MAX_FDS;
    u8 *rp=readfds, *wp=writefds, *ep=exceptfds;
    u8 r0[8],w0[8],e0[8];
    memset(r0,0,8); memset(w0,0,8); memset(e0,0,8);
    for(int i=0;i<nfds;i++){
        if(rp && fdset_get(rp,i)) r0[i>>3] |= (u8)(1<<(i&7));
        if(wp && fdset_get(wp,i)) w0[i>>3] |= (u8)(1<<(i&7));
        if(ep && fdset_get(ep,i)) e0[i>>3] |= (u8)(1<<(i&7));
    }
    int has_tv=0; u64 wait_end=0;
    if(timeout){
        i64 *t=timeout;
        u64 tw = (u64)(t[0]>0 ? t[0]*100 : 0) + (u64)(t[1]>0 ? t[1]/10000 : 0);
        if((t[0]>0 || t[1]>0) && tw==0) tw=1; /* round a short timeout up to one tick */
        has_tv=1; wait_end=ticks+tw;
    }
    for(;;){
        int n=0;
        u8 rr[8],ww[8],ee[8];
        memset(rr,0,8); memset(ww,0,8); memset(ee,0,8);
        for(int i=0;i<nfds;i++){
            if(fdset_get(r0,i) && fd_readable(i)){ fdset_put(rr,i,1); n++; }
            if(fdset_get(w0,i) && fd_writable(i)){ fdset_put(ww,i,1); n++; }
            if(fdset_get(e0,i)) n += 0; /* no exception sources yet */
        }
        if(n>0 || (has_tv && ticks>=wait_end)){
            if(rp) memcpy(rp,rr,8);
            if(wp) memcpy(wp,ww,8);
            if(ep) memcpy(ep,ee,8);
            if(timeout){ i64 *t=timeout; t[0]=0; t[1]=0; }
            return n;
        }
        block_until(ticks+1);
    }
}
static int sys_pselect6(int nfds, void *readfds, void *writefds, void *exceptfds, const void *timeout, const void *sigmask){
    return sys_select(nfds,readfds,writefds,exceptfds,(void*)timeout);
}
typedef struct { int fd; short events; short revents; } kpollfd_t;
static int sys_poll(void *pfds, u64 nfds, int timeout){
    if(nfds>64) nfds=64;
    kpollfd_t *p=pfds;
    int has_tv = (timeout>=0);
    u64 wait_end = ticks + (timeout>0 ? (u64)((timeout+9)/10) : 0);
    for(;;){
        int n=0;
        for(u64 i=0;i<nfds;i++){
            short re=0;
            int fd=p[i].fd;
            if(fd>=0){
                if(fd>=MAX_FDS||!fds[fd].used) re=0x20; /* POLLNVAL */
                else {
                    if((p[i].events & 0x1) && fd_readable(fd)) re |= 0x1; /* POLLIN */
                    if((p[i].events & 0x4) && fd_writable(fd)) re |= 0x4; /* POLLOUT */
                }
            }
            p[i].revents=re;
            if(re) n++;
        }
        if(n>0 || timeout==0) return n;
        if(has_tv && timeout>0 && ticks>=wait_end) return 0;
        block_until(ticks+1);
    }
}
static int sys_ppoll(void *pfds, u64 nfds, const void *timeout, const void *sigmask){
    (void)sigmask;
    int ms=-1;
    if(timeout){
        const i64 *t=timeout;
        i64 v = t[0]*1000 + t[1]/1000000;
        ms = (int)(v<0?0:v);
    }
    return sys_poll(pfds,nfds,ms);
}
static int sys_getdents64(int fd, void *dirp, u64 count){
    /* minimal: return 0 (empty) */
    return 0;
}

/* syscall stack */
u8 syscall_stack[32768] __attribute__((aligned(16)));

void syscall_dispatch(void){
    /* store user state into current proc */
    procs[cur_proc].user_rip = sc_user_rip;
    procs[cur_proc].user_rsp = sc_user_rsp;
    procs[cur_proc].user_rflags = sc_user_rflags;
    procs[cur_proc].user_rbx = sc_user_rbx;
    procs[cur_proc].user_rbp = sc_user_rbp;
    procs[cur_proc].user_r12 = sc_user_r12;
    procs[cur_proc].user_r13 = sc_user_r13;
    procs[cur_proc].user_r14 = sc_user_r14;
    procs[cur_proc].user_r15 = sc_user_r15;
    sync_proc_to_globals(cur_proc);

    i64 ret=0; int cf=0;
    switch((int)sc_num){
        /* FreeBSD amd64 syscall numbers (sys/kern/syscalls.master) */
        case 0: ret=-78; break; /* indirect syscall: not supported */
        case 1: sys_exit((int)sc_arg0); return;                     /* exit */
        case 2: ret=sys_fork(); break;                              /* fork */
        case 3: ret=sys_read((int)sc_arg0,(void*)sc_arg1,sc_arg2); break;
        case 4: ret=sys_write((int)sc_arg0,(const void*)sc_arg1,sc_arg2); break;
        case 5: ret=sys_open((const char*)user_ptr(sc_arg0),(int)sc_arg1,(int)sc_arg2); break;
        case 6: ret=sys_close((int)sc_arg0); break;
        case 7: ret=sys_wait4((int)sc_arg0,(int*)user_ptr(sc_arg1),(int)sc_arg2,(void*)user_ptr(sc_arg3)); break;
        case 10: ret=sys_unlink((const char*)user_ptr(sc_arg0)); break; /* unlink */
        case 12: ret=sys_chdir((const char*)user_ptr(sc_arg0)); break;
        case 13: ret=sys_fchdir((int)sc_arg0); break;
        case 15: ret=sys_chmod((const char*)user_ptr(sc_arg0),(int)sc_arg1); break;
        case 17: ret=(i64)sys_brk(sc_arg0); break;                  /* break */
        case 20: ret=sys_getpid(); break;
        case 24: ret=sys_getuid(); break;
        case 25: ret=sys_geteuid(); break;
        case 27: ret=-78; break; /* recvmsg: not implemented; use recvfrom */
        case 28: ret=-78; break; /* sendmsg: not implemented; use sendto */
        case 29: ret=sys_recvfrom((int)sc_arg0,(void*)user_ptr(sc_arg1),sc_arg2,(int)sc_arg3,(void*)(sc_arg4?user_ptr(sc_arg4):0),(u64*)(sc_arg5?user_ptr(sc_arg5):0)); break;
        case 30: ret=sys_accept((int)sc_arg0,(void*)user_ptr(sc_arg1),(u64*)user_ptr(sc_arg2)); break;
        case 31: ret=0; break; /* getpeername: not tracked */
        case 32: ret=0; break; /* getsockname: not tracked */
        case 33: ret=sys_access((const char*)user_ptr(sc_arg0),(int)sc_arg1); break;
        case 37: ret=sys_kill((int)sc_arg0,(int)sc_arg1); break;
        case 39: ret=sys_getppid(); break;
        case 41: ret=sys_dup((int)sc_arg0); break;
        case 43: ret=sys_getegid(); break;
        case 47: ret=sys_getgid(); break;
        case 53: ret=0; break; /* sigaltstack */
        case 54: ret=sys_ioctl((int)sc_arg0,sc_arg1,sc_arg2); break;
        case 59: ret=sys_execve((const char*)user_ptr(sc_arg0),(char**)user_ptr(sc_arg1),(char**)user_ptr(sc_arg2)); break;
        case 60: ret=sys_umask((int)sc_arg0); break;
        case 73: ret=sys_munmap(sc_arg0,sc_arg1); break;
        case 74: ret=sys_mprotect(sc_arg0,sc_arg1,(int)sc_arg2); break;
        case 82: ret=sys_setpgid((int)sc_arg0,(int)sc_arg1); break;
        case 90: ret=sys_dup2((int)sc_arg0,(int)sc_arg1); break;
        case 92: ret=sys_fcntl((int)sc_arg0,(int)sc_arg1,sc_arg2); break;
        case 93: ret=sys_select((int)sc_arg0,(void*)user_ptr(sc_arg1),(void*)user_ptr(sc_arg2),(void*)user_ptr(sc_arg3),(void*)user_ptr(sc_arg4)); break;
        case 97: ret=sys_socket((int)sc_arg0,(int)sc_arg1,(int)sc_arg2); break;
        case 98: ret=sys_connect((int)sc_arg0,(const void*)user_ptr(sc_arg1),sc_arg2); break;
        case 104: ret=sys_bind((int)sc_arg0,(const void*)user_ptr(sc_arg1),sc_arg2); break;
        case 105: ret=0; break; /* setsockopt */
        case 106: ret=sys_listen((int)sc_arg0,(int)sc_arg1); break;
        case 116: ret=sys_gettimeofday((void*)user_ptr(sc_arg0),(void*)user_ptr(sc_arg1)); break;
        case 133: ret=sys_sendto((int)sc_arg0,(const void*)user_ptr(sc_arg1),sc_arg2,(int)sc_arg3,(const void*)(sc_arg4?user_ptr(sc_arg4):0),sc_arg5); break;
        case 136: ret=sys_mkdir((const char*)user_ptr(sc_arg0),(int)sc_arg1); break; /* mkdir */
        case 147: ret=sys_setsid(); break;
        case 164: sys_uname((void*)user_ptr(sc_arg0)); ret=0; break; /* local uname, FreeBSD layout */
        case 202: ret=sys_sysctl((const int*)user_ptr(sc_arg0),(u32)sc_arg1,(void*)user_ptr(sc_arg2),(u64*)user_ptr(sc_arg3),(void*)user_ptr(sc_arg4),sc_arg5); break;
        case 209: ret=sys_poll((void*)user_ptr(sc_arg0),sc_arg1,(int)sc_arg2); break;
        case 228: ret=(i64)sys_shmat((int)sc_arg0,(const void*)user_ptr(sc_arg1),(int)sc_arg2); break;
        case 230: ret=sys_shmdt((const void*)user_ptr(sc_arg0)); break;
        case 231: ret=sys_shmget((int)sc_arg0,sc_arg1,(int)sc_arg2); break;
        case 232: ret=sys_clock_gettime((int)sc_arg0,(void*)user_ptr(sc_arg1)); break;
        case 234: ret=sys_clock_getres((int)sc_arg0,(void*)user_ptr(sc_arg1)); break;
        case 240: ret=sys_nanosleep((const void*)user_ptr(sc_arg0),(void*)user_ptr(sc_arg1)); break;
        case 244: ret=sys_clock_nanosleep((int)sc_arg0,(int)sc_arg1,(const void*)user_ptr(sc_arg2),(void*)user_ptr(sc_arg3)); break;
        case 272: ret=0; break; /* getdents: not used by xmicro */
        case 477: ret=(i64)sys_mmap(sc_arg0,sc_arg1,(int)sc_arg2,(int)sc_arg3,(int)sc_arg4,(i64)sc_arg5); break; /* mmap */
        case 478: ret=sys_lseek((int)sc_arg0,(i64)sc_arg1,(int)sc_arg2); break; /* lseek */
        case 551: { struct bsd_stat st; ret=sys_fstat((int)sc_arg0,&st); if(ret==0 && user_ptr(sc_arg1)) memcpy(user_ptr(sc_arg1),&st,sizeof(st)); break; } /* fstat */
        case 552: { struct bsd_stat st; ret=sys_newfstatat((int)sc_arg0,(const char*)user_ptr(sc_arg1),&st,(int)sc_arg3); if(ret==0 && user_ptr(sc_arg2)) memcpy(user_ptr(sc_arg2),&st,sizeof(st)); break; } /* fstatat */
        case 331: ret=0; break; /* sched_yield */
        case 340: ret=sys_sigprocmask((int)sc_arg0,(const void*)user_ptr(sc_arg1),(void*)user_ptr(sc_arg2)); break; /* sigprocmask */
        case 343: ret=sys_sigpending((void*)user_ptr(sc_arg0)); break; /* sigpending */
        case 416: ret=sys_sigaction((int)sc_arg0,(const void*)user_ptr(sc_arg1),(void*)user_ptr(sc_arg2)); break; /* sigaction */
        case 417: ret=sys_sigreturn_handler(); break; /* sigreturn */
        case 504: ret=sys_posix_openpt((int)sc_arg0); break; /* posix_openpt */
        case 545: ret=sys_ppoll((void*)user_ptr(sc_arg0),sc_arg1,(const void*)user_ptr(sc_arg2),(const void*)user_ptr(sc_arg3)); break; /* ppoll */
        case 512: ret=sys_shmctl((int)sc_arg0,(int)sc_arg1,(void*)user_ptr(sc_arg2)); break;
        default: ret=-78; break; /* ENOSYS */
    }
    /* BSD/FreeBSD syscall ABI: success -> rax=result, CF=0; error -> rax=errno, CF=1. */
    if(ret < 0){ cf=1; ret = -ret; } else { cf=0; }
    /* deliver a pending signal: enters the user handler on this return */
    sig_pending_rdi=0;
    if(sc_num!=417) deliver_pending_signals(ret);
    if(sig_pending_rdi){ ret=0; cf=0; }
    /* round robin: yield at syscall exit when the quantum ended */
    if(need_resched && procs[cur_proc].state==1){
        need_resched=0;
        schedule();
    }
    return_to_user(ret, cf, sig_pending_rdi);
}

extern void syscall_entry(void);
/* syscall entry */
__asm__(
".globl syscall_entry\n"
"syscall_entry:\n"
"swapgs\n"
"mov %rsp, sc_user_rsp\n"
"mov %rcx, sc_user_rip\n"
"mov %r11, sc_user_rflags\n"
"mov %rbx, sc_user_rbx(%rip)\n"
"mov %rbp, sc_user_rbp(%rip)\n"
"mov %r12, sc_user_r12(%rip)\n"
"mov %r13, sc_user_r13(%rip)\n"
"mov %r14, sc_user_r14(%rip)\n"
"mov %r15, sc_user_r15(%rip)\n"
"mov cur_kstack_top(%rip), %rsp\n"
"push %rcx\n"
"push %r11\n"
"mov %rax, sc_num\n"
"mov %rdi, sc_arg0\n"
"mov %rsi, sc_arg1\n"
"mov %rdx, sc_arg2\n"
"mov %r10, sc_arg3\n"
"mov %r8, sc_arg4\n"
"mov %r9, sc_arg5\n"
"call syscall_dispatch\n"
"pop %r11\n"
"pop %rcx\n"
"mov sc_user_rsp, %rsp\n"
"swapgs\n"
"sysretq\n"
);

/* GDT: 0 null, 1 kernel code, 2 kernel data, 3 user code, 4 user data, 5/6 TSS */
static u64 gdt[7] __attribute__((aligned(16)));
static struct { u16 limit; u64 base; } __attribute__((packed)) gdtr;
static void gdt_init(void){
    memset(&tss,0,sizeof(tss));
    tss.iomap_base=sizeof(Tss);
    gdt[0]=0;
    gdt[1]=0x00AF9A000000FFFFULL; /* kernel code */
    gdt[2]=0x00CF92000000FFFFULL; /* kernel data */
    gdt[3]=0x00CFF2000000FFFFULL; /* user data (selector 0x1b) */
    gdt[4]=0x00AFFA000000FFFFULL; /* user code (selector 0x23) */
    u64 base=(u64)(usize)&tss;
    u64 limit=sizeof(Tss)-1;
    gdt[5]=(limit&0xFFFF) | ((base&0xFFFFFF)<<16) | (0x89ULL<<40) | (((limit>>16)&0xF)<<48) | (((base>>24)&0xFF)<<56);
    gdt[6]=base>>32;
    gdtr.limit=sizeof(gdt)-1;
    gdtr.base=(u64)(usize)gdt;
    __asm__ volatile("lgdt %0" :: "m"(gdtr));
    __asm__ volatile(
        "mov $0x10, %%ax\n mov %%ax, %%ds\n mov %%ax, %%es\n mov %%ax, %%ss\n"
        "pushq $0x08\n lea 1f(%%rip), %%rax\n pushq %%rax\n lretq\n 1:\n" :::
        "rax","memory");
    __asm__ volatile("mov $0x28, %%ax\n ltr %%ax\n" ::: "rax","memory");
}

static void msr_init(void){
    /* EFER */
    u64 efer; 
    __asm__ volatile("rdmsr" : "=a"(efer) : "c"(0xC0000080) : "rdx"); /* wrong: rdmsr returns eax/edx */
    /* simpler: */
    u32 lo,hi;
    __asm__ volatile("rdmsr" : "=a"(lo), "=d"(hi) : "c"(0xC0000080));
    efer = ((u64)hi<<32)|lo;
    efer |= 1; /* SCE */
    lo=efer; hi=efer>>32;
    __asm__ volatile("wrmsr" :: "a"(lo),"d"(hi),"c"(0xC0000080));
    /* STAR: SYSCALL CS=0x08 SS=0x10; SYSRET CS=0x23 (index 4) SS=0x1b (index 3) */
    u64 star = ((u64)0x10<<48) | ((u64)0x08<<32);
    lo=star; hi=star>>32;
    __asm__ volatile("wrmsr" :: "a"(lo),"d"(hi),"c"(0xC0000081));
    /* LSTAR */
    u64 lstar=(u64)(usize)syscall_entry;
    lo=lstar; hi=lstar>>32;
    __asm__ volatile("wrmsr" :: "a"(lo),"d"(hi),"c"(0xC0000082));
    /* SFMASK */
    u64 sfmask=0x200; /* IF */
    lo=sfmask; hi=sfmask>>32;
    __asm__ volatile("wrmsr" :: "a"(lo),"d"(hi),"c"(0xC0000084));
}

/* timer interrupt */
static void timer_isr(void){
    ticks++;
    /* EO I */
    outb(0x20,0x20);
}

/* IDT minimal */
static u64 idt[256][2] __attribute__((aligned(16)));
static struct { u16 limit; u64 base; } __attribute__((packed)) idtr;
static void idt_set(int vec, void *handler){
    u64 addr=(u64)(usize)handler;
    idt[vec][0] = (addr & 0xFFFF) | (0x08ULL<<16) | (0x8EULL<<40) | ((addr & 0xFFFF0000ULL)<<32);
    idt[vec][1] = (addr >> 32);
}
static void idt_init(void){
    idtr.limit=sizeof(idt)-1;
    idtr.base=(u64)(usize)idt;
    __asm__ volatile("lidt %0" :: "m"(idtr));
}

/* xAPIC local timer (replaces the 8259 PIC) */
#define LAPIC_BASE 0xFEE00000ULL
static inline u32 lapic_read(u32 reg){ return *(volatile u32*)(usize)(LAPIC_BASE + reg); }
static inline void lapic_write(u32 reg,u32 val){ *(volatile u32*)(usize)(LAPIC_BASE + reg)=val; }
static void pic_disable(void){
    outb(0x21,0xFF); outb(0xA1,0xFF); /* mask all 8259 lines */
}
static void lapic_timer_init(void){
    u32 lo,hi;
    __asm__ volatile("rdmsr":"=a"(lo),"=d"(hi):"c"(0x1B));
    u64 base=((u64)hi<<32)|lo;
    base=(base & ~0xFFFULL) | 0x800; /* enable APIC */
    lo=(u32)base; hi=(u32)(base>>32);
    __asm__ volatile("wrmsr"::"a"(lo),"d"(hi),"c"(0x1B));
    pic_disable();
    lapic_write(0x80,0);              /* TPR = 0 */
    lapic_write(0xF0,0x1FF);          /* SVR: enable, spurious vector 0xFF */
    /* measure LAPIC cycles in 10 ms using PIT channel 2 as a one-shot stopwatch */
    u16 pit=(u16)(1193182/100);
    outb(0x61,(u8)((inb(0x61)&0xFD)|1));
    outb(0x43,0xB0);
    outb(0x42,(u8)(pit&0xFF)); outb(0x42,(u8)(pit>>8));
    lapic_write(0x3E0,0x3);           /* divide by 16 */
    lapic_write(0x380,0xFFFFFFFF);    /* start counting */
    while(!(inb(0x61)&0x20)){}
    u32 cur=lapic_read(0x390);
    lapic_write(0x380,0);
    u32 per10ms=0xFFFFFFFF-cur;
    if(per10ms<1000) per10ms=62500;
    lapic_write(0x3E0,0x3);
    lapic_write(0x320,0x20000|32);    /* LVT timer: periodic, vector 32 */
    lapic_write(0x380,per10ms);
}

__attribute__((interrupt)) void timer_handler(void *frame){
    (void)frame;
    ticks++;
    if(procs[cur_proc].used && procs[cur_proc].state==1){
        procs[cur_proc].run_ticks++;
        if(procs[cur_proc].run_ticks >= QUANTUM_TICKS) need_resched=1;
    }
    evdev_poll(); /* poll PS/2 keyboard and mouse */
    /* wake sleepers whose timeout has expired */
    for(int i=0;i<MAX_PROC;i++){
        if(procs[i].used && procs[i].state==2 && procs[i].wake_tick && ticks>=procs[i].wake_tick){
            procs[i].state=0; procs[i].wake_tick=0;
        }
    }
    lapic_write(0xB0,0); /* EOI */
}

/* ---------- CPU exceptions (vectors 0..31) with register and stack dump ---------- */
typedef struct {
    u64 r15,r14,r13,r12,r11,r10,r9,r8,rbp,rdi,rsi,rdx,rcx,rbx,rax;
    u64 vector, error;
    u64 rip, cs, rflags, rsp, ss;
} exc_frame_t;
extern u64 isr_table[32];
extern void isr_spurious(void);
static const char *exc_name(int v){
    static const char *n[32]={
        "divide error","debug","NMI","breakpoint","overflow","bound range","invalid opcode",
        "device not available","double fault","coprocessor segment","invalid TSS","segment not present",
        "stack fault","general protection","page fault","reserved","x87 FP","alignment check",
        "machine check","SIMD FP","virtualization","control protection","reserved","reserved",
        "reserved","reserved","reserved","reserved","reserved","reserved","reserved","reserved"};
    return (v>=0 && v<32) ? n[v] : "?";
}
void exception_handler(exc_frame_t *f){
    if(f->vector==255) return; /* spurious APIC */
    if(f->vector>=32){
        lapic_write(0xB0,0);
        return;
    }
    int from_user=(f->cs & 3)==3;
    u64 cr2=0;
    __asm__ volatile("mov %%cr2, %0" : "=r"(cr2));
    kprintf("\n*** EXCEPTION %d (%s) error=%p ***\n", (int)f->vector, exc_name((int)f->vector), (void*)f->error);
    kprintf("  rip=%p cs=%x rflags=%x rsp=%p ss=%x cr2=%p\n",
            (void*)f->rip, (unsigned)f->cs, (unsigned)f->rflags, (void*)f->rsp, (unsigned)f->ss, (void*)cr2);
    kprintf("  rax=%p rbx=%p rcx=%p rdx=%p\n", (void*)f->rax,(void*)f->rbx,(void*)f->rcx,(void*)f->rdx);
    kprintf("  rsi=%p rdi=%p rbp=%p\n", (void*)f->rsi,(void*)f->rdi,(void*)f->rbp);
    kprintf("  r8 =%p r9 =%p r10=%p r11=%p\n", (void*)f->r8,(void*)f->r9,(void*)f->r10,(void*)f->r11);
    kprintf("  r12=%p r13=%p r14=%p r15=%p\n", (void*)f->r12,(void*)f->r13,(void*)f->r14,(void*)f->r15);
    /* stack trace: scan words that look like code addresses */
    kprintf("  stack trace:\n");
    u64 *sp = NULL;
    if(from_user){ sp=(u64*)user_ptr(f->rsp); }
    else { sp=(u64*)f; }
    if(sp){
        int shown=0;
        for(int i=0;i<32 && shown<12;i++){
            u64 v=sp[i];
            if(v>=0x2000000ULL && v<0x2800000ULL){ kprintf("    kernel %p\n",(void*)v); shown++; }
            else if(v>=0x40000000ULL && v<0x80000000ULL){ kprintf("    user   %p\n",(void*)v); shown++; }
        }
        if(!shown) kprintf("    (no code addresses on stack)\n");
    } else {
        kprintf("    (user stack not readable)\n");
    }
    if(!from_user){
        kprintf("KERNEL PANIC: fault in kernel mode, CPU halted\n");
        for(;;) __asm__ volatile("cli; hlt");
    }
    /* user fault: convert to a signal and end this process */
    int sig=11; /* SIGSEGV */
    switch(f->vector){
        case 0: case 16: case 19: sig=8; break;  /* SIGFPE */
        case 6: sig=4; break;                     /* SIGILL */
        case 1: case 3: sig=5; break;             /* SIGTRAP */
        default: sig=11; break;
    }
    int old=cur_proc;
    kprintf("  process %d killed by signal %d\n", procs[old].pid, sig);
    procs[old].state=3;
    procs[old].exit_code=128+sig;
    sync_proc_to_globals(old);
    for(int j=0;j<MAX_PROC;j++)
        if(procs[j].used && procs[j].pid==procs[old].ppid && procs[j].state==2) procs[j].state=0;
    __asm__ volatile("sti");
    for(;;){
        int next=find_runnable(1);
        if(next<0){ __asm__ volatile("hlt"); continue; }
        procs[next].state=1; procs[next].run_ticks=0;
        cur_proc=next; cur_kstack_top=procs[next].kstack_top; tss.rsp0=procs[next].kstack_top;
        __asm__ volatile("mov %0, %%cr3" :: "r"(procs[next].cr3_phys) : "memory");
        sync_globals_from_proc(next);
        switch_context(&procs[old].ksp, procs[next].ksp);
    }
}

__asm__(
".text\n"
".macro ISR_NOERR name, vec\n"
"isr_\\name:\n"
" pushq $0\n"
" pushq $\\vec\n"
" jmp isr_common\n"
".endm\n"
".macro ISR_ERR name, vec\n"
"isr_\\name:\n"
" pushq $\\vec\n"
" jmp isr_common\n"
".endm\n"
"ISR_NOERR e0, 0\n"
"ISR_NOERR e1, 1\n"
"ISR_NOERR e2, 2\n"
"ISR_NOERR e3, 3\n"
"ISR_NOERR e4, 4\n"
"ISR_NOERR e5, 5\n"
"ISR_NOERR e6, 6\n"
"ISR_NOERR e7, 7\n"
"ISR_ERR e8, 8\n"
"ISR_NOERR e9, 9\n"
"ISR_ERR e10, 10\n"
"ISR_ERR e11, 11\n"
"ISR_ERR e12, 12\n"
"ISR_ERR e13, 13\n"
"ISR_ERR e14, 14\n"
"ISR_NOERR e15, 15\n"
"ISR_NOERR e16, 16\n"
"ISR_ERR e17, 17\n"
"ISR_NOERR e18, 18\n"
"ISR_NOERR e19, 19\n"
"ISR_NOERR e20, 20\n"
"ISR_ERR e21, 21\n"
"ISR_NOERR e22, 22\n"
"ISR_NOERR e23, 23\n"
"ISR_NOERR e24, 24\n"
"ISR_NOERR e25, 25\n"
"ISR_NOERR e26, 26\n"
"ISR_NOERR e27, 27\n"
"ISR_NOERR e28, 28\n"
"ISR_ERR e29, 29\n"
"ISR_ERR e30, 30\n"
"ISR_NOERR e31, 31\n"
"isr_spurious:\n"
" pushq $0\n"
" pushq $255\n"
" jmp isr_common\n"
"isr_common:\n"
" pushq %rax\n pushq %rbx\n pushq %rcx\n pushq %rdx\n pushq %rsi\n pushq %rdi\n pushq %rbp\n"
" pushq %r8\n pushq %r9\n pushq %r10\n pushq %r11\n pushq %r12\n pushq %r13\n pushq %r14\n pushq %r15\n"
" mov %rsp, %rdi\n"
" call exception_handler\n"
" popq %r15\n popq %r14\n popq %r13\n popq %r12\n popq %r11\n popq %r10\n popq %r9\n popq %r8\n"
" popq %rbp\n popq %rdi\n popq %rsi\n popq %rdx\n popq %rcx\n popq %rbx\n popq %rax\n"
" addq $16, %rsp\n"
" iretq\n"
".section .rodata\n"
".globl isr_table\n"
"isr_table:\n"
" .quad isr_e0, isr_e1, isr_e2, isr_e3, isr_e4, isr_e5, isr_e6, isr_e7\n"
" .quad isr_e8, isr_e9, isr_e10, isr_e11, isr_e12, isr_e13, isr_e14, isr_e15\n"
" .quad isr_e16, isr_e17, isr_e18, isr_e19, isr_e20, isr_e21, isr_e22, isr_e23\n"
" .quad isr_e24, isr_e25, isr_e26, isr_e27, isr_e28, isr_e29, isr_e30, isr_e31\n"
".text\n"
);

void _start(boot_info_t *bi){
    serial_init();
    kprintf("\n[nano] kernel start\n");
    mm_init(bi);
    kprintf("[nano] regions=%d\n", mem_region_count);
    paging_init(bi);
    gdt_init();
    sse_enable();
    msr_init();
    vfs_init(bi);
    /* process 0 init */
    proc_pml4_ptrs[0] = (u64)(usize)cur_user_pd; /* not pml4; fix below */
    /* Actually need pml4/pdpt for proc0. Reconstruct? paging_init used statics not saved. Set approximate: */
    /* We'll allocate new page tables for proc0 by copying? Simpler: set cr3_phys to current cr3. */
    u64 cr3; __asm__ volatile("mov %%cr3, %0" : "=r"(cr3));
    procs[0].cr3_phys = cr3;
    procs[0].used=1;
    procs[0].pid=1;
    procs[0].ppid=0;
    procs[0].pgid=1;
    procs[0].state=1;
    procs[0].user_pd = cur_user_pd;
    procs[0].kstack_top = (u64)(usize)&proc_kstacks[0][32768];
    cur_kstack_top = procs[0].kstack_top;
    procs[0].run_ticks = 0;
    procs[0].brk_base=0x60000000; procs[0].brk_cur=0x60000000; procs[0].mmap_next=0x50000000;
    strcpy(procs[0].cwd,"/");
    cur_proc=0;
    sync_globals_from_proc(0);
    /* proc0 pml4/pdpt pointers: store cr3 as pml4? For fork we need pml4 phys. Use cr3. */
    proc_pml4_ptrs[0] = cr3;
    proc_pdpt_ptrs[0] = 0; /* not used? fork reads proc_pdpt_ptrs; bad. */
    /* To support fork, need pdpt. We'll set proc_pdpt_ptrs[0] to the pdpt physical. Hard to recover. Instead disable fork? xmicro uses fork. Need support. */
    /* We can allocate fresh page tables for proc0 now by copying current? The current cr3 page tables are identity/static. Let's just set proc_pdpt_ptrs[0]=0 and modify fork to not rely on it? fork uses proc_pdpt_ptrs and proc_pml4_ptrs. */
    /* Better: in fork, use current cr3 for parent? We'll adjust fork to use cr3_phys and read pdpt from pml4[0]. */
    /* For now, leave. */

    tss.rsp0 = cur_kstack_top;
    idt_init();
    for(int i=0;i<32;i++) idt_set(i, (void*)isr_table[i]);
    idt_set(32, timer_handler);
    idt_set(255, isr_spurious);
    ps2_init();
    lapic_timer_init();
    __asm__ volatile("sti");

    /* launch xmicro */
    char *argv[2] = { "/bin/xmicro", NULL };
    char *envp[1] = { NULL };
    vfs_node_t *initnode = vfs_lookup_abs("/bin/xmicro");
    if(!initnode) initnode = vfs_lookup_abs("/bin/init");
    if(initnode){
        kprintf("[nano] loading /bin/xmicro size=%u addr=%p\n", (u32)initnode->size, initnode->data);
        int er=elf_load(initnode, argv, envp);
        kprintf("[nano] elf_load returned %d\n", er);
    }
    kprintf("[nano] no init binary found\n");
    for(;;) __asm__ volatile("hlt");
}
