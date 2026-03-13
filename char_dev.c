#include <linux/module.h>
#include <linux/fs.h>
#include <linux/cdev.h>
#include <linux/device.h>
#include <linux/uaccess.h>
#include <linux/mutex.h>
#include <linux/wait.h>
#include <linux/poll.h>

#define DEVICE_NAME "chardev"
#define BUFFER_SIZE 1024

#define IOCTL_CLEAR_BUFFER _IO('a', 1)

static dev_t dev_num;
static struct cdev adv_cdev;
static struct class *adv_class;

static char buffer[BUFFER_SIZE];
static int data_size = 0;

static DEFINE_MUTEX(dev_mutex);
static DECLARE_WAIT_QUEUE_HEAD(read_queue);

/* OPEN */
static int adv_open(struct inode *inode, struct file *file)
{
    printk(KERN_INFO "chardev: device opened\n");
    return 0;
}

/* RELEASE */
static int adv_release(struct inode *inode, struct file *file)
{
    printk(KERN_INFO "chardev: device closed\n");
    return 0;
}

/* READ (Blocking) */
static ssize_t adv_read(struct file *file, char __user *buf,
                        size_t len, loff_t *off)
{
    int ret;

    /* Wait until data is available */
    wait_event_interruptible(read_queue, data_size > 0);

    mutex_lock(&dev_mutex);

    if (len > data_size)
        len = data_size;

    ret = copy_to_user(buf, buffer, len);

    if (ret) {
        mutex_unlock(&dev_mutex);
        return -EFAULT;
    }

    data_size = 0;

    mutex_unlock(&dev_mutex);

    printk(KERN_INFO "chardev: read %zu bytes\n", len);

    return len;
}

/* WRITE */
static ssize_t adv_write(struct file *file, const char __user *buf,
                         size_t len, loff_t *off)
{
    if (len > BUFFER_SIZE)
        len = BUFFER_SIZE;

    mutex_lock(&dev_mutex);

    if (copy_from_user(buffer, buf, len)) {
        mutex_unlock(&dev_mutex);
        return -EFAULT;
    }

    data_size = len;

    mutex_unlock(&dev_mutex);

    /* Wake up readers */
    wake_up_interruptible(&read_queue);

    printk(KERN_INFO "chardev: wrote %zu bytes\n", len);

    return len;
}

/* IOCTL */
static long adv_ioctl(struct file *file,
                      unsigned int cmd, unsigned long arg)
{
    switch (cmd) {

    case IOCTL_CLEAR_BUFFER:
        mutex_lock(&dev_mutex);
        data_size = 0;
        memset(buffer, 0, BUFFER_SIZE);
        mutex_unlock(&dev_mutex);

        printk(KERN_INFO "chardev: buffer cleared\n");
        break;

    default:
        return -EINVAL;
    }

    return 0;
}

/* POLL */
static __poll_t adv_poll(struct file *file, poll_table *wait)
{
    __poll_t mask = 0;

    poll_wait(file, &read_queue, wait);

    if (data_size > 0)
        mask |= POLLIN | POLLRDNORM;

    return mask;
}

/* FILE OPERATIONS */
static struct file_operations fops = {
    .owner = THIS_MODULE,
    .open = adv_open,
    .release = adv_release,
    .read = adv_read,
    .write = adv_write,
    .unlocked_ioctl = adv_ioctl,
    .poll = adv_poll,
};

/* INIT */
static int __init adv_driver_init(void)
{
    int ret;

    ret = alloc_chrdev_region(&dev_num, 0, 1, DEVICE_NAME);
    if (ret < 0)
        return ret;

    cdev_init(&adv_cdev, &fops);

    ret = cdev_add(&adv_cdev, dev_num, 1);
    if (ret < 0)
        goto unregister;

    adv_class = class_create("chardev_class");
    if (IS_ERR(adv_class)) {
        unregister_chrdev_region(dev_num, 1);
        return PTR_ERR(adv_class);
    }

    device_create(adv_class, NULL, dev_num, NULL, DEVICE_NAME);

    printk(KERN_INFO "chardev loaded\n");
    printk(KERN_INFO "Major:%d Minor:%d\n", MAJOR(dev_num), MINOR(dev_num));

    return 0;

unregister:
    unregister_chrdev_region(dev_num, 1);
    return ret;
}

/* EXIT */
static void __exit adv_driver_exit(void)
{
    device_destroy(adv_class, dev_num);
    class_destroy(adv_class);
    cdev_del(&adv_cdev);
    unregister_chrdev_region(dev_num, 1);

    printk(KERN_INFO "chardev unloaded\n");
}

module_init(adv_driver_init);
module_exit(adv_driver_exit);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Charan Pedumuru");
MODULE_DESCRIPTION("Character Device Driver");