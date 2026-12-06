/*************************************************
Copyright (C), 2026-2040    , Hang Zhou Chang Chuan Co., Ltd.
文件名:	timer_app.c
作  者:	钱锐      版本: V1.0     新建日期: 2026.12.06
描  述: 定时器控制gpio led应用程序
备  注:
修改记录:

  1.  日期: 2026.12.06
      作者: 钱锐
      内容:
          1) 此为模板第一个版本；
      版本:V1.0

*************************************************/

#include <stdio.h>
#include <stdlib.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/ioctl.h>

#define GPIO_LED_NAME   "/dev/timer"

#define OPEN_TIMER_CMD          (_IO(0xEF, 0x1))        //打开定时器命令
#define CLOSE_TIMER_CMD         (_IO(0xEF, 0x2))        //关闭定时器命令
#define SET_TIMER_PERIOD_CMD    (_IO(0xEF, 0x3))        //设置定时器周期命令

int main(int argc, char* argv[])
{
    int ret = 0;
    int fd = -1;
    int data = 0;
    int timer_period = 0;

    if(argc < 2)
    {
        printf("Please input:\n\txxx.elf cmd\n\teg: xxx.elf cmd(cmd = 1/2/3)\n");
        return -1;
    }

    data = atoi(argv[1]);

    fd = open(GPIO_LED_NAME, O_RDWR);
    if(fd < 0)
    {
        printf("%s: open is failed\n", __func__);
        return -1;
    }

    switch (data)
    {
    case 1:         //打开定时器，默认为200ms
    {
        ret = ioctl(fd, OPEN_TIMER_CMD);
        if(ret)
        {
            printf("%s: ioctl is failed\n", __func__);
        }
    }
    break;
    case 2:         //关闭定时器
    {
        ret = ioctl(fd, CLOSE_TIMER_CMD);
        if(ret)
        {
            printf("%s: ioctl is failed\n", __func__);
        }
    }
    break;
    case 3:         //设置定时器周期
    {   
        printf("Pelase input timer period: unit ms\n");

        scanf("%d", &timer_period);

        ret = ioctl(fd, SET_TIMER_PERIOD_CMD, timer_period);
        if(ret)
        {
            printf("%s: ioctl is failed\n", __func__);
        }
        else
        {
            printf("Timer period set successed\n");
        }
    }
    break;
    default:
        break;
    }

    close(fd);
    fd = -1;

    return 0;
}

