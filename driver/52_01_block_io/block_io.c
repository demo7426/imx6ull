/*************************************************
Copyright (C), 2026-2040    , Hang Zhou Chang Chuan Co., Ltd.
文件名:	block_io.c
作  者:	钱锐      版本: V1.0     新建日期: 2026.12.16
描  述: 按键中断输入阻塞式驱动
备  注:
修改记录:

  1.  日期: 2026.12.16
      作者: 钱锐
      内容:
          1) 此为模板第一个版本；
      版本:V1.0

  2.  日期: 2026.12.19
      作者: 钱锐
      内容:
          1) 新增扩展自定义等待队列实现阻塞式IO驱动；
      版本:V1.1

*************************************************/

#include <linux/device.h>
#include <linux/module.h>
#include <linux/init.h>
#include <linux/kernel.h>
#include <linux/cdev.h>
#include <linux/fs.h>
#include <linux/of.h>
#include <linux/of_gpio.h>
#include <linux/uaccess.h>
#include <linux/delay.h>
#include <linux/interrupt.h>
#include <linux/kfifo.h>
#include <linux/wait.h>

#define KEY_COUNT       1
#define KEY_NAME        "key_irp_block"

#define KEY_PRESS       0           //按键按下
#define KEY_RELEASE     1           //按键释放

#define FIFO_ITEMS      256         /* 元素个数，必须是 2 的幂 */

struct irp_key_desc{
    int gpio;                                       //gpio
    int irp_num;                                    //中断号
    char irp_name[32];                              //中断名称

    struct timer_list timer;    //定时器

    DECLARE_KFIFO_PTR(fifo, s32);   /* 只声明元数据，缓冲区待 alloc */

    wait_queue_head_t wait;     //等待队列头
};

struct gpio_key_info{
    dev_t dev_id;                                   //设备id
    struct cdev cdev;                               //cdev
    struct class* class;                            //类
    struct device *device;                          //设备
    int major;                                      //主设备号
    int minor;                                      //次设备号

    struct irp_key_desc irp_key_desc[KEY_COUNT];
    // atomic_t key_input_value;                       //按键输入值
};

static int gpio_key_open(struct inode *node, struct file *file);
static int gpio_key_release(struct inode *node, struct file *file);
static ssize_t gpio_key_write(struct file *file, const char __user *buffer, size_t count, loff_t *pos);
static ssize_t gpio_key_read(struct file *file, char __user * buffer, size_t size, loff_t * pos);

static irqreturn_t key_irq_call_back_dunc(int irp, void *dev);     //中断处理函数

static void timer_callback_func(unsigned long arg);
static void timer_init(struct irp_key_desc* irp_key_desc);

const struct file_operations g_file_ops = {
    .owner = THIS_MODULE,
    .open = gpio_key_open,
    .write = gpio_key_write,
    .read = gpio_key_read,
    .release = gpio_key_release,
};

static struct gpio_key_info g_gpio_key_info;

static int gpio_key_open(struct inode *node, struct file *file)
{
    int i = 0;

    file->private_data = &g_gpio_key_info;

    for (i = 0; i < KEY_COUNT; i++)     //清除之前的数据
    {
        kfifo_reset(&g_gpio_key_info.irp_key_desc[i].fifo);
    }

    return 0;
}

static int gpio_key_release(struct inode *node, struct file *file)
{
    file->private_data = NULL;

    return 0;
}

static ssize_t gpio_key_write(struct file *file, const char __user *buffer, size_t count, loff_t *pos)
{
    return 0;
}

static ssize_t gpio_key_read(struct file *file, char __user * buffer, size_t size, loff_t * pos)
{
    int ret = 0;
    unsigned int copied = 0;
    struct gpio_key_info* key_info = file->private_data;

    if(key_info == NULL || buffer == NULL || size < sizeof(s32))
    {
        printk(KERN_ERR "%s: input param is error, key_info = %p, buffer = %p, size = %d\n", __func__, key_info, buffer, size);
        return -EINVAL;
    }

    //默认读取第一个按键的值

#if 0
    ret = wait_event_interruptible(key_info->irp_key_desc[0].wait, !kfifo_is_empty(&key_info->irp_key_desc[0].fifo));
    if(ret)
    {
        return -EAGAIN;
    }
#else   //自定义等待队列项
    
    while(kfifo_is_empty(&key_info->irp_key_desc[0].fifo))      //防止被虚假唤醒
    {
        DECLARE_WAITQUEUE(wait, current);                           //定义一个等待队列项

        add_wait_queue(&key_info->irp_key_desc[0].wait, &wait);     //将等待队列项添加到等待队列中
        __set_current_state(TASK_INTERRUPTIBLE);                    //设置当前任务状态为TASK_INTERRUPTIBLE，可以被信息打断
        schedule();             //睡眠当前任务，等待后续被唤醒

        __set_current_state(TASK_RUNNING);                          //设置当前任务状态为TASK_RUNNING（正在运行）
        remove_wait_queue(&key_info->irp_key_desc[0].wait, &wait);  //将等待队列项从等待队列中移除

        if(signal_pending(current))
        {
            //被外部信号唤醒
            return -ERESTARTSYS;
        }
    }

#endif

    ret = kfifo_to_user(&key_info->irp_key_desc[0].fifo, buffer, sizeof(u32), &copied);
    if (ret)
    {
        printk(KERN_ERR "%s: kfifo_to_user failed\n", __func__);
        return -EFAULT;
    }

    return copied;
}

static void timer_callback_func(unsigned long arg)
{
    int ret = 0;
    int led_value = 0;      //当前led灯的状态
    struct irp_key_desc *irp_key_desc = (struct irp_key_desc*)arg;

    ret = gpio_direction_input(irp_key_desc->gpio);     //设置为输入
    if(ret)
    {
        printk(KERN_ERR "%s: gpio_direction_input failed\n", __func__);
        return;
    }

    led_value = gpio_get_value(irp_key_desc->gpio); 
    led_value = led_value == 0? KEY_PRESS: KEY_RELEASE;
    
    if(kfifo_put(&irp_key_desc->fifo, led_value) == 0)
    {
        //irp_key_desc.fifo 满了
        printk(KERN_ERR "%s: kfifo_put failed\n", __func__);
    }
    else    
    {
        //唤醒进程
        wake_up_interruptible(&irp_key_desc->wait);
    }

    return;
}

static void timer_init(struct irp_key_desc* irp_key_desc)
{
    init_timer(&irp_key_desc->timer);     //初始化定时器

    irp_key_desc->timer.function = timer_callback_func;
    irp_key_desc->timer.data = (unsigned long)irp_key_desc;

    // add_timer(&irp_key_desc->timer);      //注册定时器，且定时器回调函数在下一个 tick 就被执行，故不直接添加
}

static irqreturn_t key_irq_call_back_dunc(int irp, void *dev)
{
    struct irp_key_desc* irp_key_desc = (struct irp_key_desc*)dev;
    if(!irp_key_desc)
    {
        printk(KERN_ERR "%s: input parameter is error.\n", __func__);
        return IRQ_RETVAL(IRQ_NONE);
    }

    mod_timer(&irp_key_desc->timer, jiffies + msecs_to_jiffies(20));

    // printk(KERN_INFO "%s: irp = %d, enter.\n", __func__, irp);

    return IRQ_RETVAL(IRQ_HANDLED);
}

static int __init gpio_init(void)
{
    int ret = 0;
    int i = 0;
    char gpio_names[32] = { 0 };        //gpio名称
    struct device_node *np = NULL;

    memset(&g_gpio_key_info, 0, sizeof g_gpio_key_info);

    g_gpio_key_info.major = 0;

    //创建设备号
    if(g_gpio_key_info.major)
    {
        g_gpio_key_info.dev_id = MKDEV(g_gpio_key_info.major, g_gpio_key_info.minor);
        ret = register_chrdev_region(g_gpio_key_info.dev_id, KEY_COUNT, KEY_NAME);

    }
    else
    {
        ret = alloc_chrdev_region(&g_gpio_key_info.dev_id, 0, KEY_COUNT, KEY_NAME);
        g_gpio_key_info.major = MAJOR(g_gpio_key_info.dev_id);
        g_gpio_key_info.minor = MINOR(g_gpio_key_info.dev_id);
    }

    if (ret)
    {
		printk(KERN_ERR "%s: Couldn't chrdev_region, ret=%d\n", __func__, ret);
        goto chrdev_region_error;
    }

    cdev_init(&g_gpio_key_info.cdev, &g_file_ops);                                      //初始化字符设备
    g_gpio_key_info.cdev.owner = THIS_MODULE;
    ret = cdev_add(&g_gpio_key_info.cdev, g_gpio_key_info.dev_id, KEY_COUNT);      //将字符设备添加到内核
	if (ret) {
		printk(KERN_ERR "%s: Couldn't cdev_add, ret=%d\n", __func__, ret);
        goto cdev_add_error;
	}

    //创建类
    g_gpio_key_info.class = class_create(THIS_MODULE, KEY_NAME);
    if (IS_ERR(g_gpio_key_info.class)) {
		printk(KERN_ERR "%s: Couldn't class_create, ret=%d\n", __func__, ret);
		ret = PTR_ERR(g_gpio_key_info.class);
		goto class_create_error;
	}

    //创建设备
    g_gpio_key_info.device = device_create(g_gpio_key_info.class, NULL, g_gpio_key_info.dev_id, NULL, KEY_NAME);
    if (IS_ERR(g_gpio_key_info.device)) {
		printk(KERN_ERR "%s: Couldn't device_create, ret=%d\n", __func__, ret);
		ret = PTR_ERR(g_gpio_key_info.class);
		goto device_create_error;
	}

    np = of_find_compatible_node(NULL, NULL, "atkalpha-key");
    if(!np)
    {
        printk(KERN_ERR "%s: failed did not find atkalpha-led node\n", __func__);
        goto of_find_compatible_node_error;
    }

    for (i = 0; i < KEY_COUNT; i++)
        g_gpio_key_info.irp_key_desc[i].gpio = -1;      //初始化

    for (i = 0; i < KEY_COUNT; i++)
    {
        g_gpio_key_info.irp_key_desc[i].gpio = of_get_named_gpio(np, "key-gpio", 0);
        if(g_gpio_key_info.irp_key_desc[i].gpio < 0)
        {
            printk(KERN_ERR "%s: of_get_named_gpio failed\n", __func__);
            goto of_get_named_gpio_error;
        }

        printk(KERN_INFO "key_gpio[%d] = %d\n", i, g_gpio_key_info.irp_key_desc[i].gpio);

        memset(gpio_names, 0, sizeof gpio_names);
        sprintf(gpio_names, "key_%d", i);
        ret = gpio_request(g_gpio_key_info.irp_key_desc[i].gpio, gpio_names);
        if(ret)
        {
            printk(KERN_ERR "%s: gpio_request failed\n", __func__);
            goto gpio_request_error;
        }

        gpio_direction_input(g_gpio_key_info.irp_key_desc[i].gpio);    
        // atomic_set(&g_gpio_key_info.key_input_value, KEY_RELEASE);  //设置按键的初始状态为释放状态
    }

    of_node_put(np);        //减少设备树节点（Device Tree Node）的引用计数

    for (i = 0; i < KEY_COUNT; i++)
    {
        g_gpio_key_info.irp_key_desc[i].irp_num = -1;

        init_waitqueue_head(&g_gpio_key_info.irp_key_desc[i].wait);         //初始化等待队列头
    }

#if 0
    for (i = 0; i < KEY_COUNT; i++)
        g_gpio_key_info.irp_key_desc[i].irp_num = irq_of_parse_and_map(np, i);     //获取中断号
#else
    for (i = 0; i < KEY_COUNT; i++)
        g_gpio_key_info.irp_key_desc[i].irp_num = gpio_to_irq(g_gpio_key_info.irp_key_desc[i].gpio);     //获取中断号
#endif
    
    //注册中断处理函数
    for (i = 0; i < KEY_COUNT; i++)
    {
        memset(g_gpio_key_info.irp_key_desc[i].irp_name, 0, sizeof g_gpio_key_info.irp_key_desc[i].irp_name);
        sprintf(g_gpio_key_info.irp_key_desc[i].irp_name, "key_irq_%d", i);

        ret = request_irq(
            g_gpio_key_info.irp_key_desc[i].irp_num, 
            key_irq_call_back_dunc, 
            IRQF_TRIGGER_RISING | IRQF_TRIGGER_FALLING, 
            g_gpio_key_info.irp_key_desc[i].irp_name,
            g_gpio_key_info.irp_key_desc + i
            );
        if(ret)
        {
            printk(KERN_ERR "%s: request_irq failed\n", __func__);
            goto request_irq_error;
        }

        /* 关键：DECLARE_KFIFO_PTR 之后必须 alloc，否则 buffer 是空的 */
        ret = kfifo_alloc(&g_gpio_key_info.irp_key_desc[i].fifo, FIFO_ITEMS, GFP_KERNEL);
        if (ret)
        {
            printk(KERN_ERR "%s: request_irq failed\n", __func__);
            goto request_irq_error;
        }

        timer_init(g_gpio_key_info.irp_key_desc + i);
    }

    printk(KERN_INFO "%s: successed\n", __func__);

    return 0;

//异常处理
request_irq_error:
    for (i = 0; i < KEY_COUNT; i++)     
    {
        //释放中断号
        if(g_gpio_key_info.irp_key_desc[i].irp_num >= 0)
        {
            free_irq(g_gpio_key_info.irp_key_desc[i].irp_num, NULL);
            g_gpio_key_info.irp_key_desc[i].irp_num = -1;
        }
    }

gpio_request_error:
    for (i = 0; i < KEY_COUNT; i++)
    {
        gpio_free(g_gpio_key_info.irp_key_desc[i].gpio);
        g_gpio_key_info.irp_key_desc[i].gpio = -1;
    }
    
of_get_named_gpio_error:
    of_node_put(np);        //减少设备树节点（Device Tree Node）的引用计数
of_find_compatible_node_error:

device_create_error:
    class_destroy(g_gpio_key_info.class);
class_create_error:
    cdev_del(&g_gpio_key_info.cdev);
cdev_add_error:
    unregister_chrdev_region(g_gpio_key_info.dev_id, KEY_COUNT);
chrdev_region_error:
    printk(KERN_INFO "%s: failed", __func__);

    return ret;
}

static void __exit gpio_exit(void)
{
    int i = 0;

    for (i = 0; i < KEY_COUNT; i++)     
    {
        //释放中断号
        if(g_gpio_key_info.irp_key_desc[i].irp_num >= 0)
        {
            free_irq(g_gpio_key_info.irp_key_desc[i].irp_num, g_gpio_key_info.irp_key_desc + i);
            g_gpio_key_info.irp_key_desc[i].irp_num = -1;
        }

        kfifo_free(&g_gpio_key_info.irp_key_desc[i].fifo);

        del_timer_sync(&g_gpio_key_info.irp_key_desc[i].timer);

        //释放gpio
        if(g_gpio_key_info.irp_key_desc[i].gpio >= 0)
        {
            gpio_free(g_gpio_key_info.irp_key_desc[i].gpio);
            g_gpio_key_info.irp_key_desc[i].gpio = -1;
        }
    }
    
    device_del(g_gpio_key_info.device);
    class_destroy(g_gpio_key_info.class);

    cdev_del(&g_gpio_key_info.cdev);
    unregister_chrdev_region(g_gpio_key_info.dev_id, KEY_COUNT);

    printk(KERN_INFO "%s: successed\n", __func__);
}

module_init(gpio_init);
module_exit(gpio_exit);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("qianrui");
MODULE_DESCRIPTION("this is a gpio led driver");

