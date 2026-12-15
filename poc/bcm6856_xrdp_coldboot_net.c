// SPDX-License-Identifier: GPL-2.0
#include <linux/module.h>
#include <linux/etherdevice.h>
#include <linux/hrtimer.h>
#include <linux/iopoll.h>
#include <linux/rtnetlink.h>
#include <linux/delay.h>
#include <linux/vmalloc.h>
#include <linux/workqueue.h>
#include <net/net_namespace.h>
#include <linux/bitfield.h>
#include "bcm6856_xrdp_r12_hw.h"

#define STRIDE 128
#define HEADROOM 18
#define MAX_FRAME 1522
#define UMAC_CMD_SPEED GENMASK(3, 2)
#define UMAC_CMD_HD BIT(10)
#define MAX_CHAIN DIV_ROUND_UP(MAX_FRAME + STRIDE - 1, STRIDE)
#define NBN 2048
#define NSLOT 64
#define NDATA 4096
#define NINST 8192
#define NCTX 384
static bool loopback;
module_param(loopback, bool, 0644);
static const u32 physeq[] = {0x10115f,0x30115f,0x30111e,0x301100,0x101100,0x101000};
enum { G, DATA, INST, SB, PS, DSP, TX, RX, DMA, MAC, PHY, MIB, MAPS };
static const struct { u32 addr, size; } maps[] = {
 [G]={0x82d00000,0x100}, [DATA]={0x82c00000,0x4000}, [INST]={0x82c10000,0x8600},
 [SB]={0x82d99000,0x9c}, [PS]={0x82600000,NBN*STRIDE}, [DSP]={0x82d80000,0x4000},
 [TX]={0x82d90000,0x1000}, [RX]={0x82d94000,0x1000}, [DMA]={0x82d99800,0x1000},
 [MAC]={0x82da0000,0x400}, [PHY]={0x82db2208,4}, [MIB]={0x82da8000,0x400},
};
struct r12 {
 struct net_device *nd;
 struct napi_struct napi;
 struct hrtimer timer;
 struct delayed_work link_work;
 u32 phy_state[4];
 spinlock_t lock;
 void __iomem *m[MAPS];
 u32 *image_old;
 struct { void __iomem *reg; u32 value; } undo[ARRAY_SIZE(txcfg)+ARRAY_SIZE(rcfg)+8];
 unsigned int nr, phy_steps, slot;
 bool claimed, core_saved, hw_ready, running, pending, failed, active_loop;
 unsigned long tx_deadline;
 u32 tx_mib, ack, invalid, matches, fault, hwtx0;
 u32 bac0, gr0, gb0, rfcs0, flr0;
 u16 tx_chain[MAX_CHAIN];
 unsigned int tx_count;
 unsigned int tx_len;
 u8 tx_data[MAX_FRAME];
 u8 rx_data[MAX_FRAME];
 struct rtnl_link_stats64 stats;
};

static struct net_device *device;

static int setreg(struct r12 *p, void __iomem *r, u32 value)
{
 if(p->nr>=ARRAY_SIZE(p->undo)) return -ENOSPC;
 p->undo[p->nr].reg = r;
 p->undo[p->nr++].value = readl(r);
 writel(value,r);
 return readl(r)==value ? 0 : -EIO;
}

static void __iomem *cfg_reg(struct r12 *p, u32 a)
{
 unsigned int i;
 for (i=DSP; i<=DMA; i++)
  if (a>=maps[i].addr && a-maps[i].addr < maps[i].size)
   return p->m[i]+a-maps[i].addr;
 return NULL;
}

static int region(void __iomem *r, unsigned int n, u32 *old,
                  const u32 *new, unsigned int count, u32 fill, bool restore)
{
 unsigned int i, bad=0;
 for(i=0;i<n;i++) {
  u32 v = restore ? old[i] : i<count && (new[i] || !fill) ? new[i] : fill;
  writel(v,r+4*i);
 }
 for(i=0;i<n;i++) {
  u32 v = restore ? old[i] : i<count && (new[i] || !fill) ? new[i] : fill;
  bad += readl(r+4*i)!=v;
 }
 return bad;
}

static unsigned int restore(struct r12 *p)
{
 unsigned int bad=0,i;
 if (p->core_saved) {
  writel(0x01015e00,p->m[G]);
  bad += readl(p->m[G])!=0x01015e00;
  udelay(100);
 }
 while(p->nr) {
  void __iomem *r=p->undo[--p->nr].reg;
  writel(p->undo[p->nr].value,r);
  bad += readl(r)!=p->undo[p->nr].value;
 }
 if(p->core_saved) {
  bad += region(p->m[INST],NINST,p->image_old+NDATA,NULL,0,0,true);
  bad += region(p->m[DATA],NDATA,p->image_old,NULL,0,0,true);
  bad += region(p->m[INST]+0x8000,NCTX,p->image_old+NDATA+NINST,NULL,0,0,true);
  p->core_saved=false;
 }
 if(p->phy_steps) {
  for(i=p->phy_steps-1;i>0;i--) {
   writel(physeq[i-1],p->m[PHY]);
   bad += readl(p->m[PHY])!=physeq[i-1];
   usleep_range(1000,1500);
  }
  writel(0x10105f,p->m[PHY]);
  bad += readl(p->m[PHY])!=0x10105f;
  p->phy_steps=0;
 }
 kvfree(p->image_old);
 p->image_old=NULL;
 for(i=0;i<MAPS;i++) if(p->m[i]) {
  iounmap(p->m[i]); p->m[i]=NULL;
 }
 p->claimed=false;
 return bad;
}

static int sbpm_prepare(struct r12 *p)
{
 void __iomem *s=p->m[SB];
 u32 start=readl(s), ready=start, allocated;
 if(start==0x817fc000) {
  /* R6: bit31 is hardware READY, not a second command. */
  writel(0x01ffc000,s);
  if(readl_poll_timeout(s,ready,ready==0x81ffc000,10,10000)) return -ETIMEDOUT;
 } else if(start!=0x81ffc000) return -EBUSY;
 allocated=readl(s+0x98);
 if(allocated>=NBN) return -ENOSPC;
 p->bac0=allocated;
 netdev_info(p->nd,"SBPM INIT_FREE=%08x->%08x GL_BAC=%u free=%u\n",
             start,ready,allocated,NBN-allocated);
 return 0;
}

static int setup_hw(struct r12 *p)
{
 void __iomem *d,*r;
 unsigned int i;
 int rc;
 for(i=0;i<MAPS;i++) {
  p->m[i]=ioremap(maps[i].addr,maps[i].size);
  if(!p->m[i]) return -ENOMEM;
 }
 d=p->m[DSP];
 if (readl(p->m[G])!=0x01015e00 || readl(p->m[G]+0x44) || readl(p->m[G]+0x4c) ||
     readl(p->m[PHY])!=0x10105f || readl(p->m[MAC]+8)!=0x010000d8 ||
     readl(p->m[MAC]+0x14)!=0x5ee ||
     !readl(p->m[SB]+0x4c) || readl(d)!=0x350000 || readl(d+4) ||
     readl(d+0x604) || readl(d+0x620) || readl(d+0x2700) || readl(d+0x270c) ||
     readl(d+0x4d4) || readl(d+0x4dc) || readl(p->m[RX]+0x3c)) return -EBUSY;
 p->image_old=kvmalloc_array(NDATA+NINST+NCTX,sizeof(u32),GFP_KERNEL);
 if(!p->image_old) return -ENOMEM;
 for(i=0;i<NDATA;i++) p->image_old[i]=readl(p->m[DATA]+4*i);
 for(i=0;i<NINST;i++) p->image_old[NDATA+i]=readl(p->m[INST]+4*i);
 for(i=0;i<NCTX;i++) p->image_old[NDATA+NINST+i]=readl(p->m[INST]+0x8000+4*i);
 for(i=0;i<NDATA;i++) if(readl(p->m[DATA]+4*i)!=p->image_old[i]) return -EBUSY;
 rc=sbpm_prepare(p);
 if(rc) return rc;
 p->core_saved=true;
 if(region(p->m[DATA],NDATA,NULL,data0,ARRAY_SIZE(data0),0,false) ||
    region(p->m[INST],NINST,NULL,image,ARRAY_SIZE(image),0xfc,false) ||
    region(p->m[INST]+0x8000,NCTX,NULL,ctx,ARRAY_SIZE(ctx),0,false)) return -EIO;
 for(i=0;i<ARRAY_SIZE(physeq);i++) {
  p->phy_steps=i+1;
  writel(physeq[i],p->m[PHY]);
  if(readl(p->m[PHY])!=physeq[i]) return -EIO;
  if(i!=4) usleep_range(1000,1500);
 }
 msleep(3000);
 if(readl(p->m[PHY])!=0x101000) return -EIO;
 for(i=0;i<ARRAY_SIZE(txcfg);i++) {
  r=cfg_reg(p,txcfg[i].a);
  if(!r || readl(r)==0xdeadbeef || setreg(p,r,txcfg[i].v)) return -EIO;
 }
 for(i=0;i<1023;i++) {
  r=d+0x3000+4*i;
  writel(4*(i+1),r);
  if(readl(r)!=4*(i+1)) return -EIO;
 }
 for(i=0;i<ARRAY_SIZE(rcfg);i++) {
  r=cfg_reg(p,rcfg[i].a);
  if(!r || readl(r)==0xdeadbeef || readl(r)==~0U ||
     setreg(p,r,(rcfg[i].a==0x82d94028 || rcfg[i].a==0x82d9402c ?
                (MAX_FRAME+ETH_FCS_LEN)*0x10001u : rcfg[i].v)|
                (rcfg[i].a==0x82d80000 ? readl(r)&0xffff0000 : 0))) return -EIO;
 }
 if(setreg(p,p->m[G]+0x44,0x826) || setreg(p,p->m[G]+0x4c,4)) return -EIO;
 p->hwtx0=readl(p->m[MIB]+0xa8);
 writel(0x01015e01,p->m[G]);
 return readl(p->m[G])==0x01015e01 ? 0 : -EIO;
}

static bool failed(struct r12 *p, unsigned int reason)
{
 p->failed=true;
 p->fault=reason;
 netif_stop_queue(p->nd);
 return false;
}

static bool release_chain(struct r12 *p, u32 bn, bool rx);

/* One outstanding descriptor. Runner owns the chain after publication. */
static netdev_tx_t transmit(struct sk_buff *skb, struct net_device *nd)
{
 struct r12 *p=netdev_priv(nd);
 void __iomem *pd=p->m[DATA]+0x50, *s=p->m[SB];
 unsigned long flags;
 unsigned int n=max_t(unsigned int,skb->len,ETH_ZLEN);
 unsigned int pos=0,count=0,i;
 u32 reply,bn,head=0;
 spin_lock_irqsave(&p->lock,flags);
 if(p->pending || p->failed) {
  netif_stop_queue(nd);
  spin_unlock_irqrestore(&p->lock,flags);
  return NETDEV_TX_BUSY;
 }
 if(skb->len<ETH_HLEN || n>MAX_FRAME || skb_copy_bits(skb,0,p->tx_data,skb->len)) goto drop;
 memset(p->tx_data+skb->len,0,n-skb->len);
 if(ioread32be(pd+4)&0x3fff) {failed(p,1);goto drop;}
 while(pos<n) {
  unsigned int bytes=min_t(unsigned int,STRIDE,n-pos);
  writel(30U<<14,s+4);
  if(readl_poll_timeout_atomic(s+8,reply,reply&BIT(31),1,1000)) {
   failed(p,2); goto free_prefix;
  }
  if(!(reply&1)) goto free_prefix;
  bn=(reply>>1)&0x3fff;
  if(bn>=NBN) {failed(p,3);goto free_prefix;}
  for(i=0;i<count;i++) if(p->tx_chain[i]==bn) {failed(p,3);goto free_prefix;}
  if(count) {
   writel(p->tx_chain[count-1]|BIT(14)|(bn<<16),s+0x1c);
   if(readl_poll_timeout_atomic(s+0x20,reply,(reply&(BIT(31)|BIT(30)))==BIT(31),1,1000)) {
    /* Ownership is ambiguous; do not free either possible chain. */
    failed(p,7); goto drop;
   }
   if(!(reply&1)) {release_chain(p,bn,false);failed(p,7);goto free_prefix;}
  } else head=bn;
  p->tx_chain[count++]=bn;
  memcpy_toio(p->m[PS]+bn*STRIDE,p->tx_data+pos,bytes);
  pos+=bytes;
 }
 p->tx_count=count; p->tx_len=n; p->tx_mib=readl(p->m[MIB]+0xa8);
 p->pending=true;
 p->tx_deadline=jiffies+max_t(unsigned long,1,HZ/4);
 netif_stop_queue(nd);
 writel(0,pd);
 iowrite32be(0x80000000|(count<<14),pd+4);
 iowrite32be(0x40000000|p->tx_chain[count-1],pd+8);
 iowrite32be(0x40000000|head,pd+12);
 iowrite32be(32,p->m[DATA]+0xdc);
 /* Only the low half is republished, preserving LAST and count[6:2]. */
 wmb(); iowrite16be(((count&3)<<14)|n,pd+6);
 wmb(); writel(1,p->m[G]+4);
 spin_unlock_irqrestore(&p->lock,flags);
 dev_consume_skb_any(skb);
 return NETDEV_TX_OK;
 free_prefix:
 if(count) release_chain(p,head,false);
 drop:
 p->stats.tx_dropped++;
 spin_unlock_irqrestore(&p->lock,flags);
 dev_kfree_skb_any(skb);
 return NETDEV_TX_OK;
}

static bool release_chain(struct r12 *p, u32 bn, bool rx)
{
 void __iomem *s=p->m[SB];
 u32 v;
 writel(bn|(18U<<14)|BIT(31),s+0x38);
 if(readl_poll_timeout_atomic(s+0x3c,v,v&BIT(31),1,1000) || !(v&1))
  return rx ? false : failed(p,4);
 if(rx) p->ack++;
 return true;
}

static int walk_rx_chain(struct r12 *p, u32 bn, u32 len, u32 skip, bool copy)
{
 void __iomem *s=p->m[SB];
 u16 seen[MAX_CHAIN];
 unsigned int count=0,pos=0,i;
 u32 reply;
 if(skip>=STRIDE) return -EINVAL;
 for(;;) {
  unsigned int bytes=copy ? min_t(unsigned int,len-pos,STRIDE-skip) : 0;
  if(bn>=NBN || count>=ARRAY_SIZE(seen)) return -EINVAL;
  for(i=0;i<count;i++) if(seen[i]==bn) return -EINVAL;
  if(p->active_loop && p->pending)
   for(i=0;i<p->tx_count;i++) if(p->tx_chain[i]==bn) return -EINVAL;
  seen[count++]=bn;
  if(bytes) memcpy_fromio(p->rx_data+pos,p->m[PS]+bn*STRIDE+skip,bytes);
  pos+=bytes; skip=0;
  writel(bn,s+0x24);
  if(readl_poll_timeout_atomic(s+0x28,reply,!(reply&BIT(30)),1,1000)) return -ETIMEDOUT;
  if(!(reply&1)) return -EIO;
  if(reply&BIT(15)) return !copy || pos==len ? 0 : -EMSGSIZE;
  if(copy && pos==len) return -EMSGSIZE;
  bn=(reply>>1)&0x3fff;
 }
}

static int poll(struct napi_struct *napi, int budget)
{
 struct r12 *p=container_of(napi,struct r12,napi);
 unsigned long flags;
 int done=0;
 if(!budget) return 0;
 while(done<budget) {
  struct sk_buff *skb=NULL;
  void __iomem *pd;
  u32 w,bn,len,off;
  bool match=false,reclaim=false;
  spin_lock_irqsave(&p->lock,flags);
  pd=p->m[DATA]+0x800+16*p->slot;
  w=ioread32be(pd+4);
  if(!w) goto unlock_stop;
  bn=ioread32be(pd)>>14;
  off=(ioread32be(pd+8)>>6)&127;
  len=(w>>2)&16383;
  if(bn<NBN && !(w&BIT(16)) && len>=ETH_HLEN && len<=MAX_FRAME &&
     !walk_rx_chain(p,bn,len,HEADROOM+off,true)) {
   match=p->active_loop && p->pending && len==p->tx_len && !memcmp(p->rx_data,p->tx_data,len);
   skb=netdev_alloc_skb_ip_align(p->nd,len);
   if(skb) skb_put_data(skb,p->rx_data,len);
   reclaim=true;
  } else {
   p->invalid++;
   p->stats.rx_errors++;
   /* Never pass an out-of-range, non-SBPM or unverified chain to FREE. */
   reclaim=bn<NBN && !(w&BIT(16)) && !walk_rx_chain(p,bn,0,0,false);
  }
  writel(0,pd+12); writel(0,pd+8); writel(0,pd); wmb(); writel(0,pd+4);
  if(readl(pd+4) || (reclaim && !release_chain(p,bn,true))) {
   p->stats.rx_errors++;
   dev_kfree_skb_any(skb);
   skb=NULL;
  }
  p->slot=(p->slot+1)%NSLOT;
  done++;
  if(skb) {
   p->stats.rx_packets++; p->stats.rx_bytes+=len;
   p->matches+=match;
  } else p->stats.rx_dropped++;
  spin_unlock_irqrestore(&p->lock,flags);
  if(skb) {skb->protocol=eth_type_trans(skb,p->nd); napi_gro_receive(napi,skb);}
  continue;
 unlock_stop:
  spin_unlock_irqrestore(&p->lock,flags);
  break;
 }
 spin_lock_irqsave(&p->lock,flags);
 if(!p->failed && p->pending && (!p->active_loop || p->matches>p->stats.tx_packets) &&
    readl(p->m[MIB]+0xa8)!=p->tx_mib && !(ioread32be(p->m[DATA]+0x54)&0x3fff)) {
  p->stats.tx_packets++; p->stats.tx_bytes+=p->tx_len;
  p->pending=false;
  if(p->stats.tx_packets==16 || p->stats.tx_packets==256) {
   u32 bac=readl(p->m[SB]+0x98);
   netdev_info(p->nd,"checkpoint TX=%llu RX=%llu GL_BAC=%u free_bn=%u\n",
               p->stats.tx_packets,p->stats.rx_packets,bac,bac<=NBN?NBN-bac:0);
  }
  if(READ_ONCE(p->running)) netif_wake_queue(p->nd);
 } else if(!p->failed && p->pending && time_after_eq(jiffies,p->tx_deadline) &&
           !(ioread32be(p->m[DATA]+0x54)&0x3fff)) {
  /* Descriptor consumed; hardware owns BN reclamation even if the frame
   * never reached the MAC/loopback. Never overwrite a live descriptor. */
  p->stats.tx_errors++;
  p->pending=false;
  if(READ_ONCE(p->running)) netif_wake_queue(p->nd);
 }
 spin_unlock_irqrestore(&p->lock,flags);
 if(done<budget) napi_complete_done(napi,done);
 return done;
}

static enum hrtimer_restart tick(struct hrtimer *t)
{
 struct r12 *p=container_of(t,struct r12,timer);
 if(!READ_ONCE(p->running)) return HRTIMER_NORESTART;
 napi_schedule(&p->napi);
 hrtimer_forward_now(t,ns_to_ktime(READ_ONCE(p->pending)?250000:1000000));
 return HRTIMER_RESTART;
}

static void get_stats(struct net_device *nd, struct rtnl_link_stats64 *out)
{
 struct r12 *p=netdev_priv(nd);
 unsigned long flags;
 spin_lock_irqsave(&p->lock,flags);
 *out=p->stats;
 spin_unlock_irqrestore(&p->lock,flags);
}

static void rx_diagnostics(struct r12 *p, bool baseline)
{
 static const u16 offsets[]={0x108,0x10c,0x110,0x114,0x118,0x11c,0x124,0x12c};
 void __iomem *m=p->m[MIB], *rx=p->m[RX], *d=p->m[DSP];
 u32 gr=readl(m+0x28), gb=readl(m+0x2c), rfcs=readl(m+0x38), flr=readl(m+0x4c);
 u32 input=readl(rx+0x100), errs[ARRAY_SIZE(offsets)], w[4]={0};
 unsigned int i,j,valid=0,first=NSLOT;
 for(i=0;i<ARRAY_SIZE(offsets);i++) errs[i]=readl(rx+offsets[i]);
 if(baseline) {
  p->gr0=gr; p->gb0=gb; p->rfcs0=rfcs; p->flr0=flr;
 } else for(i=0;i<NSLOT;i++) {
  void __iomem *pd=p->m[DATA]+0x800+i*16;
  if(!ioread32be(pd+4)) continue;
  valid++;
  if(first!=NSLOT) continue;
  first=i;
  for(j=0;j<4;j++) w[j]=ioread32be(pd+4*j);
 }
 netdev_info(p->nd,"%s RX GRPKT=%u GRBYT=%u RFCS=%u FLR=%u BBH_INPKT=%u DISPCONG=%u RXERR=%u/%u/%u/%u/%u/%u/%u/%u qin=%u qout=%u drop=%u FIFO_valid=%u first=%u PD=%08x/%08x/%08x/%08x\n",
             baseline?"baseline":"stop delta",baseline?gr:gr-p->gr0,baseline?gb:gb-p->gb0,
             baseline?rfcs:rfcs-p->rfcs0,baseline?flr:flr-p->flr0,input,errs[5],
             errs[0],errs[1],errs[2],errs[3],errs[4],errs[5],errs[6],errs[7],
             readl(d+0x2008),readl(d+0x2004),readl(d+0x2710),valid,first,w[0],w[1],w[2],w[3]);
}

static int mdio_read(void __iomem *m, void __iomem *sel, unsigned int id, unsigned int reg)
{
 u32 v;
 if(readl(sel) || !(readl(m+4)&1) || (readl(m)&(BIT(29)|BIT(28)))) return -EBUSY;
 writel(BIT(29)|(2U<<26)|(id<<21)|(reg<<16),m);
 if(readl_poll_timeout(m,v,!(v&BIT(29)),5,2000)) return -ETIMEDOUT;
 return v&BIT(28)?-EIO:v&0xffff;
}

static int log_copper_links(struct r12 *p)
{
 struct net_device *nd=p->nd;
 static const int rate[]={0,10,10,100,0,100,1000,1000};
 void __iomem *m=ioremap(0xff802060,8), *sel=ioremap(0xff85a068,4);
 unsigned int id;
 int mode0=0;
 if(!m || !sel) goto out;
 for(id=1;id<=4;id++) {
  int latched=mdio_read(m,sel,id,1), live,aux,mode;
  live=latched<0?latched:mdio_read(m,sel,id,1);
  aux=live<0?live:mdio_read(m,sel,id,0x19);
  if(live<=0 || aux<0 || live==0xffff || aux==0xffff) {
   if(p->phy_state[id-1]!=0) netdev_info(nd,"PHYAD=%u unavailable BMSR=%d AUXSTAT=%d\n",id,live,aux);
   p->phy_state[id-1]=0;
   continue;
  }
  mode=(aux>>8)&7;
  if(p->phy_state[id-1]!=((u32)live<<16|aux))
   netdev_info(nd,"PHYAD=%u BMSR=%04x/%04x AUXSTAT=%04x link=%u speed=%d duplex=%s\n",
              id,latched,live,aux,!!(live&4),(live&4)?rate[mode]:0,
              (live&4)&&rate[mode]?(mode==2||mode==5||mode==7?"full":"half"):"unknown");
  if(id==1 && (live&4) && (p->phy_state[id-1]==~0U || !(p->phy_state[id-1]&BIT(18)))) {
   int bmcr=mdio_read(m,sel,id,0), anar=mdio_read(m,sel,id,4);
   int lpa=mdio_read(m,sel,id,5), gctl=mdio_read(m,sel,id,9);
   int gstat=mdio_read(m,sel,id,10);
   if(bmcr<0 || anar<0 || lpa<0 || gctl<0 || gstat<0)
    netdev_warn(nd,"PHYAD=1 register read error: %d/%d/%d/%d/%d\n",bmcr,anar,lpa,gctl,gstat);
   else
    netdev_info(nd,"PHYAD=1 Clause22 BMCR=%04x BMSR=%04x ANAR=%04x ANLPAR=%04x CTRL1000=%04x STAT1000=%04x AUXSTAT=%04x\n",
                bmcr,live,anar,lpa,gctl,gstat,aux);
  }
  p->phy_state[id-1]=(u32)live<<16|aux;
  /* Until the board map is verified, retain the R13 p0 policy only. */
  if(id==1 && (live&4) && (aux&4) && rate[mode]) mode0=mode;
 }
 out:
 if(m) iounmap(m);
 if(sel) iounmap(sel);
 return mode0;
}

static void copper_poll(struct work_struct *work)
{
 struct r12 *p=container_of(to_delayed_work(work),struct r12,link_work);
 unsigned long flags;
 u32 old,cmd,speed;
 int mode;
 if(!READ_ONCE(p->running)) return;
 mode=log_copper_links(p);
 if(!READ_ONCE(p->running)) return;
 if(!mode) netif_carrier_off(p->nd);
 else {
  speed=mode<=2?0:mode<=5?1:2;
  spin_lock_irqsave(&p->lock,flags);
  old=readl(p->m[MAC]+8);
  cmd=(old&~(UMAC_CMD_SPEED|UMAC_CMD_HD))|FIELD_PREP(UMAC_CMD_SPEED,speed);
  if(mode==1 || mode==3 || mode==6) cmd|=UMAC_CMD_HD;
  if(cmd!=old && !p->pending) {writel(cmd,p->m[MAC]+8);old=readl(p->m[MAC]+8);}
  if(old==cmd && !netif_carrier_ok(p->nd))
   netdev_info(p->nd,"UNIMAC p0 CMD=%08x speed_field=%u duplex=%s\n",old,
               (unsigned int)FIELD_GET(UMAC_CMD_SPEED,old),old&UMAC_CMD_HD?"half":"full");
  if(old==cmd) netif_carrier_on(p->nd);
  else netif_carrier_off(p->nd);
  spin_unlock_irqrestore(&p->lock,flags);
 }
 schedule_delayed_work(&p->link_work,HZ);
}

static int open_net(struct net_device *nd)
{
 struct net_device *native=__dev_get_by_name(&init_net,"eth0");
 struct r12 *p=netdev_priv(nd);
 int rc;
 unsigned long flags;
 u32 cmd;
 if(!native || netif_running(native) || dev_net(nd)!=&init_net) return -EBUSY;
 if(!p->hw_ready) {
  p->claimed=true;
  rc=setup_hw(p);
  if(rc) {
   netdev_err(nd,"setup failed rc=%d restore bad=%u\n",rc,restore(p));
   return rc;
  }
  /* Save the original command exactly once for module_exit. */
  rc=setreg(p,p->m[MAC]+8,0x010000d8);
  if(!rc) rc=setreg(p,p->m[MAC]+0x14,MAX_FRAME+ETH_FCS_LEN);
  if(rc) {restore(p);return rc;}
  p->hw_ready=true;
  p->slot=0;
 }
 if(p->pending || p->failed) return -EIO;
 p->active_loop=READ_ONCE(loopback);
 cmd=0x010000db|(p->active_loop?BIT(15):0);
 writel(cmd,p->m[MAC]+8);
 if(readl(p->m[MAC]+8)!=cmd) {p->failed=true;return -EIO;}
 p->bac0=readl(p->m[SB]+0x98);
 p->hwtx0=readl(p->m[MIB]+0xa8);
 spin_lock_irqsave(&p->lock,flags);
 p->ack=0; p->invalid=0; p->matches=0; p->fault=0;
 memset(&p->stats,0,sizeof(p->stats));
 spin_unlock_irqrestore(&p->lock,flags);
 rx_diagnostics(p,true);
 napi_enable(&p->napi);
 WRITE_ONCE(p->running,true);
 hrtimer_start(&p->timer,ms_to_ktime(1),HRTIMER_MODE_REL);
 if(p->active_loop) netif_carrier_on(nd);
 else {
  memset(p->phy_state,0xff,sizeof(p->phy_state));
  schedule_delayed_work(&p->link_work,HZ);
 }
 netif_start_queue(nd);
 netdev_info(nd,"opened loopback=%u wire-frame limit=%u FIFO_consumer=%u\n",p->active_loop,MAX_FRAME,p->slot);
 return 0;
}

static int stop_net(struct net_device *nd)
{
 struct r12 *p=netdev_priv(nd);
 unsigned int i,bad;
 u32 hwtx,bac;
 WRITE_ONCE(p->running,false);
 cancel_delayed_work_sync(&p->link_work);
 netif_tx_disable(nd);
 hrtimer_cancel(&p->timer);
 /* Allow the last TX and any looped RX to complete before stopping the core. */
 for(i=0;i<300;i++) {
  napi_schedule(&p->napi);
  usleep_range(1000,1500);
  if(!READ_ONCE(p->pending)) break;
 }
 napi_disable(&p->napi);
 netif_carrier_off(nd);
 writel(0x010000d8,p->m[MAC]+8);
 bad=readl(p->m[MAC]+8)!=0x010000d8;
 if(bad) p->failed=true;
 hwtx=readl(p->m[MIB]+0xa8)-p->hwtx0;
 bac=readl(p->m[SB]+0x98);
 rx_diagnostics(p,false);
 netdev_info(nd,"stop TX=%llu RX=%llu matches=%u SA18_ACK=%u GTPKT_delta=%u invalid=%u pending=%u fault=%u MAC_disable_bad=%u GL_BAC=%u free_bn_before=%u free_bn_after=%u FIFO_consumer=%u\n",
              p->stats.tx_packets,p->stats.rx_packets,p->matches,p->ack,hwtx,p->invalid,p->pending,p->fault,bad,bac,p->bac0<=NBN?NBN-p->bac0:0,bac<=NBN?NBN-bac:0,p->slot);
 return 0;
}

static void cb7_tx_timeout(struct net_device *nd, unsigned int queue)
{
 struct r12 *p=netdev_priv(nd);
 if(READ_ONCE(p->running)) napi_schedule(&p->napi);
 netdev_warn(nd,"XRDP TX watchdog queue %u; retaining hardware-owned descriptors\n",queue);
}

static int guard_eth0(struct notifier_block *nb, unsigned long event, void *info)
{
 struct net_device *nd=netdev_notifier_info_to_dev(info);
 if(event==NETDEV_PRE_UP && device && dev_net(nd)==&init_net && !strcmp(nd->name,"eth0") &&
    ((struct r12 *)netdev_priv(device))->claimed) return notifier_from_errno(-EBUSY);
 return NOTIFY_DONE;
}
static struct notifier_block guard={.notifier_call=guard_eth0};
static const struct net_device_ops ops={
 .ndo_open=open_net,.ndo_stop=stop_net,.ndo_start_xmit=transmit,.ndo_get_stats64=get_stats,
 .ndo_set_mac_address=eth_mac_addr,.ndo_validate_addr=eth_validate_addr,
 .ndo_tx_timeout=cb7_tx_timeout,
};

static int __init r12_init(void)
{
 int rc;
 struct net_device *nd;
 struct r12 *p;
 nd=alloc_netdev(sizeof(*p),"ethx0",NET_NAME_USER,ether_setup);
 if(!nd) return -ENOMEM;
 p=netdev_priv(nd);p->nd=nd;
 spin_lock_init(&p->lock);
 netif_napi_add(nd,&p->napi,poll);
 hrtimer_init(&p->timer,CLOCK_MONOTONIC,HRTIMER_MODE_REL);
 p->timer.function=tick;
 INIT_DELAYED_WORK(&p->link_work,copper_poll);
 nd->netdev_ops=&ops;
 nd->features=0; nd->hw_features=0;
 nd->mtu=ETH_DATA_LEN; nd->max_mtu=ETH_DATA_LEN;
 nd->min_mtu=68;
 nd->watchdog_timeo=HZ;
 nd->tx_queue_len=32;
 {
  struct net_device *native=dev_get_by_name(&init_net,"eth0");
  if(native) {eth_hw_addr_set(nd,native->dev_addr);dev_put(native);}
  else eth_hw_addr_random(nd);
 }
 netif_carrier_off(nd);
 device=nd;
 rc=register_netdevice_notifier(&guard);
 if(rc) goto free;
 rc=register_netdev(nd);
 if(!rc) return 0;
 unregister_netdevice_notifier(&guard);
 free:
 device=NULL;
 netif_napi_del(&p->napi);
 free_netdev(nd);
 return rc;
}
static void __exit r12_exit(void)
{
 struct r12 *p=netdev_priv(device);
 unregister_netdev(device);
 if(p->hw_ready) netdev_info(device,"exit restore bad=%u\n",restore(p));
 unregister_netdevice_notifier(&guard);
 netif_napi_del(&p->napi);
 free_netdev(device);
 device=NULL;
}
module_init(r12_init);
module_exit(r12_exit);
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("BCM6856 XRDP R15 wired chained-SBPM copper bring-up netdev");
